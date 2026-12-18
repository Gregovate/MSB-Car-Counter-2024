#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include "traffic/BeamTimeline.h"
#include <atomic>
#include <driver/gpio.h>
#include <soc/gpio_struct.h>
#include <esp_intr_alloc.h>
#include <esp_timer.h>

namespace {
// DRAM-only ISR state, power-of-two queue. No allocation, strings, flash tables,
// logging, I2C, SD, MQTT or count callbacks are reachable from this ISR.
struct Edge {uint32_t us,levels;};
constexpr uint32_t capacity=2048;
DRAM_ATTR Edge edges[capacity];
DRAM_ATTR volatile uint32_t head=0,dropped=0;
DRAM_ATTR uint32_t oldestWait=0;
DRAM_ATTR bool ringFilled=false;
constexpr uint32_t waitSetting = 0x80000000UL;
constexpr uint32_t readback = 0x40000000UL;
DRAM_ATTR uint32_t lastPins=0;
DRAM_ATTR uint32_t maskA=0,maskB=0;
DRAM_ATTR bool highA=false,highB=false;
DRAM_ATTR portMUX_TYPE captureMux=portMUX_INITIALIZER_UNLOCKED;
// Each consumer has its own cursor. An SD stall may delay accounting but
// cannot stop the lamp task from observing the next car.
struct Reader {
    traffic::BeamTimeline timeline;
    uint32_t tail = 0, lastService = 0;
    unsigned wait = 0;
    bool draining = false;
};
Reader accounting, presentation;
unsigned latestWait = 0; // Protected by captureMux.
uint32_t capturedEpoch=0;bool capturedTimeKnown=false;
bool initialized=false,captureOk=false,eventActive=false;
uint32_t eventMillis=0;
std::atomic<uint32_t> maxGap{0};
// Called with captureMux held. Remember the delay at the oldest retained
// edge so a reader can still qualify complete vehicles following an overflow.
void IRAM_ATTR appendEdge(uint32_t us, uint32_t levels) {
    if (!(levels & waitSetting)) lastPins=levels & 3U;
    const uint32_t slot=head & (capacity-1);
    if (ringFilled && (edges[slot].levels & waitSetting)) oldestWait=edges[slot].levels & ~waitSetting;
    edges[slot]={us,levels};
    ++head;
    if (slot==capacity-1) ringFilled=true;
}
// Read the pair together. GPIO33 and GPIO32 share the same input register.
// Read under captureMux so a delayed ISR cannot enqueue an older pair after
// a foreground sample. Both capture paths timestamp the actual observation.
inline uint32_t IRAM_ATTR readBeamPins() {
    const uint32_t lo=GPIO.in,hi=GPIO.in1.val;
    return ((highA?hi:lo)&maskA?1U:0U)|((highB?hi:lo)&maskB?2U:0U);
}
void IRAM_ATTR captureEdge(void*) {
    portENTER_CRITICAL_ISR(&captureMux);
    const uint32_t levels=readBeamPins();
    const uint32_t us=static_cast<uint32_t>(esp_timer_get_time());
    appendEdge(us,levels);
    portEXIT_CRITICAL_ISR(&captureMux);
}
// Caller holds captureMux. Preserve a changed level once for every reader.
// Never backdate a missed notification or synthesize a completed passage.
uint64_t checkPinsLocked() {
    const uint32_t pins=readBeamPins();
    const uint64_t nowUs=esp_timer_get_time();
    if(pins!=lastPins) appendEdge(static_cast<uint32_t>(nowUs),pins|readback);
    return nowUs;
}
}
// This third cursor is foreground-only. It never advances, resets, or holds up
// either detector reader. No socket access or formatting under the capture lock.
bool nextRawBeamSample(RawBeamSample& sample, bool newSession) {
    static uint32_t cursor=0;
    static uint64_t throughUs=0;
    static bool seeded=false;
    if (!captureOk) return false;
    Edge edge{};
    portENTER_CRITICAL(&captureMux);
    const uint32_t queued=head-cursor;
    const uint64_t nowUs=(newSession || !queued) ? checkPinsLocked() : esp_timer_get_time();
    // Only low 32 bits of microseconds are stored in the ring. A long delay
    // makes their epoch ambiguous even if the buffer has not filled.
    const bool gap=queued>capacity || (queued && nowUs-throughUs>=4000000000ULL);
    const bool snapshot=newSession || gap || !queued;
    if (snapshot) {
        // A gap skips stale telemetry only. Both detector cursors keep their
        // place and receive the same current physical sample.
        if(gap && !newSession) checkPinsLocked();
        edge.levels=lastPins;
        cursor=head;
    } else {
        edge=edges[cursor & (capacity-1)];
        ++cursor;
    }
    portEXIT_CRITICAL(&captureMux);
    throughUs=snapshot ? nowUs : nowUs-uint32_t(uint32_t(nowUs)-edge.us);
    // Settings updates share this ring. Never turn them into beam changes.
    if (edge.levels & waitSetting) return false;
    // The very first ring entry seeds the detector at boot. A reconnect
    // discards earlier queued slots rather than playing old traffic as live.
    const uint32_t seed=(!seeded && queued && queued<=capacity)?1U:0U;
    seeded=true;
    sample={throughUs,edge.levels & 3U,snapshot ? queued-seed : 0U,
            newSession ? "sync" : gap ? "gap" : (snapshot || (edge.levels & readback)) ? "readback" : "edge"};
    return true;
}

void initializeBeamCapture(int aPin,int bPin) {
    if(initialized)return;
    initialized=true;accounting.lastService=millis();
    if(aPin<0 || bPin<0 || aPin>39 || bPin>39 || aPin==bPin)return;
    highA=aPin>=32;highB=bPin>=32;maskA=1UL<<(aPin%32);maskB=1UL<<(bPin%32);
    // Refuse an existing ISR service: its interrupt allocation flags are unknown.
    // ESP_INTR_FLAG_IRAM permits this handler while flash cache is disabled.
    if(gpio_install_isr_service(ESP_INTR_FLAG_IRAM)!=ESP_OK)return;
    if(gpio_set_intr_type(static_cast<gpio_num_t>(aPin),GPIO_INTR_ANYEDGE)!=ESP_OK ||
       gpio_set_intr_type(static_cast<gpio_num_t>(bPin),GPIO_INTR_ANYEDGE)!=ESP_OK ||
       gpio_isr_handler_add(static_cast<gpio_num_t>(aPin),captureEdge,nullptr)!=ESP_OK ||
       gpio_isr_handler_add(static_cast<gpio_num_t>(bPin),captureEdge,nullptr)!=ESP_OK)return;
    captureOk=true;captureEdge(nullptr); // Seed actual boot occupancy; never invent an edge.
}
// Before starting the live task, clone the exact foreground debounce state.
// This includes a car which was already on a beam during startup.
void startPresentationReader(unsigned wait) {
    portENTER_CRITICAL(&captureMux);
    latestWait=oldestWait=accounting.wait=wait;
    portEXIT_CRITICAL(&captureMux);
    presentation=accounting;
}
void captureWaitSetting(unsigned wait) {
    // Put threshold changes in the same chronological stream as the edges.
    // A delayed reader then uses the setting that applied at the vehicle.
    portENTER_CRITICAL(&captureMux);
    if (wait != latestWait) {
        latestWait=wait;
        appendEdge(static_cast<uint32_t>(esp_timer_get_time()),waitSetting|wait);
    }
    portEXIT_CRITICAL(&captureMux);
}
unsigned capturedWaitSetting(bool liveReader) {
    return liveReader ? presentation.wait : accounting.wait;
}
namespace {
void drainReader(Reader& reader,bool liveReader,uint32_t debounceMs,BeamSampleSink sink) {
    if(reader.draining || !captureOk)return;
    reader.draining=true;
    const uint32_t now=millis();
    const uint32_t gap=now-reader.lastService;
    if(liveReader || !livePassagesEnabled()){
        if(gap>maxGap.load())maxGap.store(gap);
    }
    bool ambiguous=gap>=4000000UL;
    reader.lastService=now;
    for(;;) {
        Edge edge{};
        bool available=false, lost=false;
        uint64_t boundaryUs;
        portENTER_CRITICAL(&captureMux);
        // Poll on every caught-up pass, even with MQTT down and no interrupt.
        // A stalled reader consumes older changes before advancing to now.
        boundaryUs=(head==reader.tail) ? checkPinsLocked() : esp_timer_get_time();
        const uint32_t availableEdges=head-reader.tail;
        if((ambiguous && availableEdges) || availableEdges>capacity) {
            const uint32_t missing=availableEdges>capacity ? availableEdges-capacity : 1U;
            dropped=missing>UINT32_MAX-dropped ? UINT32_MAX : dropped+missing;
            if (ambiguous) {
                // The microsecond timestamps can no longer be dated reliably.
                reader.tail=head;reader.wait=latestWait;
                edge.levels=readBeamPins();
            } else {
                // The first partial crossing is unknown. Rearm at the first
                // observed both-clear and process the rest of the retained ring.
                reader.tail=head-capacity;reader.wait=oldestWait;
            }
            lost=true;
        } else if(availableEdges) {
            edge=edges[reader.tail & (capacity-1)];
            ++reader.tail;
            available=true;
        }
        portEXIT_CRITICAL(&captureMux);
        if(lost) {
            const bool seedPins=ambiguous;
            ambiguous=false;
            reader.timeline=traffic::BeamTimeline{};
            if(liveReader)resetLivePassageAfterLoss();
            else {
                resetBeamDetectorAfterLoss();
                if(livePassagesEnabled())resetAccountingPassageAfterLoss();
            }
            if(seedPins)reader.timeline.edge(static_cast<uint32_t>(boundaryUs/1000),edge.levels&1,edge.levels&2,debounceMs,sink);
            continue;
        }
        if(!available) {
            reader.timeline.finish(static_cast<uint32_t>(boundaryUs/1000),debounceMs,sink);
            break;
        }
        const uint32_t at=static_cast<uint32_t>((boundaryUs-uint32_t(uint32_t(boundaryUs)-edge.us))/1000);
        if(edge.levels & waitSetting) {
            reader.timeline.finish(at,debounceMs,sink);
            reader.wait=edge.levels & ~waitSetting;
        } else {
            reader.timeline.edge(at,edge.levels&1,edge.levels&2,debounceMs,sink);
        }
    }
    if(!liveReader)clearCountEventTime();
    reader.draining=false;
}
}
void serviceBeamCapture(uint32_t debounceMs,BeamSampleSink sink) {
    drainReader(accounting,false,debounceMs,sink);
}
void servicePresentationCapture(uint32_t debounceMs,BeamSampleSink sink) {
    drainReader(presentation,true,debounceMs,sink);
}
uint32_t beamCaptureDropped(){
    portENTER_CRITICAL(&captureMux);
    const uint32_t value=dropped;
    portEXIT_CRITICAL(&captureMux);
    return value;
}
uint32_t beamCaptureMaxGapMs(){return maxGap.load();}
const char* beamCaptureHealth(){return !captureOk?"ISR_START_FAILED":livePassageStartFailed()?"LIVE_TASK_START_FAILED":beamCaptureDropped()?"OVERFLOW_REVIEW_COUNTS":"OK";}
void publishBeamCaptureHealth() {
    String base=String(topic_base_path)+"/System/";
    publishMQTT((base+"beamCaptureHealth").c_str(),beamCaptureHealth(),true);
    publishMQTT((base+"beamCaptureDropped").c_str(),String(beamCaptureDropped()),true);
    publishMQTT((base+"beamDrainMaxGapMs").c_str(),String(maxGap),true);
}
void setCountEventMillis(uint32_t ms){eventMillis=ms;eventActive=true;capturedTimeKnown=false;}
void clearCountEventTime(){eventActive=false;}
DateTime countEventTime() {
    if(!eventActive)return rtc.now();
    if(capturedTimeKnown)return DateTime(capturedEpoch);
    DateTime now=rtc.now();
    uint32_t age=(millis()-eventMillis)/1000U;
    capturedEpoch=now.unixtime()>=age?now.unixtime()-age:0;capturedTimeKnown=true;
    return DateTime(capturedEpoch);
}
bool countEventClockValid(){return rtcReady && !rtc.lostPower() && countEventTime().isValid() && countEventTime().year()==recordingYear();}

bool recordingBeamsQuiet() {
    // Read only. A new edge restarts the quiet period even if both pins cleared.
    static uint32_t seen=0, since=0;
    const uint32_t now=millis();
    const bool usePresentation=livePassagesEnabled();
    portENTER_CRITICAL(&captureMux);
    // Car drains presentation and Gate drains accounting. Both tails
    // advance under this lock. Looking at an unused reader blocks forever.
    const uint32_t cursor=head;
    const bool clear=captureOk && !eventActive &&
        (usePresentation?presentation.tail:accounting.tail)==cursor && !lastPins && !readBeamPins();
    portEXIT_CRITICAL(&captureMux);
    if(!clear || seen!=cursor || !since){seen=cursor;since=now;return false;}
    return uint32_t(now-since)>=10000U;
}
