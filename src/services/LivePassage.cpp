#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include <atomic>
#include <esp_system.h>

namespace {
StaticSemaphore_t displayStorage;
// Recursive because a foreground refresh can call liveDisplayCount under lock.
SemaphoreHandle_t displayMutex=xSemaphoreCreateRecursiveMutexStatic(&displayStorage);
traffic::CarDetector live, dated;
bool lossPending=false,captureDelayed=false;

// The Gate capture timeline supplies timestamped debounced levels. The
// foreground consumes the decisions once, without resampling or retiming.
// Each event carries the wait setting in force at its captured timestamp.
// One writer and one reader. Never hold a display lock during handoff.
struct Scan {uint32_t at; uint16_t wait; uint8_t levels; uint8_t result;};
constexpr unsigned scanCapacity=768;
Scan scans[scanCapacity];
std::atomic<unsigned> written{0},readCount{0};
std::atomic<unsigned> alarmMs{60000};
std::atomic<bool> enabled{false};
unsigned debounceMs,minimumMs;
unsigned writeSlot=0,readSlot=0;
bool previousA=false,previousB=false,alarmSent=false,dispatching=false;

// Allow for queued A and a separate B release. Include the one currently
// being processed and an approach in progress when the worker was started.
constexpr unsigned creditCapacity=scanCapacity/2+2;
uint32_t creditAt[creditCapacity]{};
unsigned firstCredit=0,credits=0;
bool settling=false,applied=false,creditOverflow=false;
uint32_t settlingAt=0;

enum Lamp { Keep, Approach, Red, Counted };
Lamp nextLamp=Keep;
bool redrawCount=false;
int savedBase=0;
uint32_t windowStart=0,windowLength=0,lastFinishedAt=0;
std::atomic<uint32_t> confirmedAt{0};
bool workerUnavailable=false;
void refreshWindow() {
    static unsigned long checked=0;
    static bool first=true;
    if(!first && millis()-checked<1000UL)return;
    first=false;checked=millis();
    const uint32_t length=liveCountWindowMs();
    CounterDisplayLock lock;
    windowStart=checked;windowLength=length;
}

// Never derive a count from the time this task happened to resume. These
// levels and this timestamp have already passed the shared capture filter.
void applyCapturedSample(uint32_t at,bool a,bool b) {
    const bool reset=lossPending;
    const bool armed=live.armed;
    const bool changed=a!=previousA || b!=previousB;
    const auto prior=live.phase;
    const bool hadB=live.sawB;
    const unsigned wait=capturedWaitSetting(true);
    live.update(a,b,at,minimumMs,wait);
    previousA=a;previousB=b;
    if(live.started || (!live.active() && !a && !b))alarmSent=false;
    const bool alarm=!alarmSent && live.blocked(at,alarmMs.load());
    // Completing X clears the foreground latch. A still stuck HIGH must
    // be able to report again without starting another passage.
    if(live.finished) alarmSent=false;
    else if(alarm) alarmSent=true;
    if(armed==live.armed && !live.started && !live.finished && !changed && prior==live.phase && hadB==live.sawB && !alarm && !reset)return;

    const unsigned pos=written.load(std::memory_order_relaxed);
    // Apply backpressure only if the loop has fallen a full buffer behind.
    // Loops delayed by SD or network work cannot overwrite an accepted car.
    while(pos-readCount.load(std::memory_order_acquire)>=scanCapacity)vTaskDelay(1);
    const uint8_t levels=static_cast<uint8_t>(a | (b<<1) | (captureDelayed<<2) | (reset<<3));
    // Keep the decision authoritative even while foreground I/O is stalled.
    const uint8_t result=live.started | (live.finished<<1) | (live.accepted<<2);
    scans[writeSlot]={at,static_cast<uint16_t>(wait),levels,result};
    lossPending=false;captureDelayed=false;
    writeSlot=(writeSlot+1)%scanCapacity;

    setLiveIdleOwnership(live.active() || live.finished);
    if((live.started && !strcmp(live.reason,"PENDING")) ||
       (live.finished && !live.accepted && !strcmp(live.reason,"A_ONLY"))) nextLamp=Approach;
    if(live.phase==traffic::CarDetector::BothHigh && prior!=live.phase)nextLamp=Red;
    if(live.finished && live.accepted) {
        CounterDisplayLock lock;
        lastFinishedAt=at;
        nextLamp=Counted;
        if(uint32_t(at-windowStart)<windowLength) {
            if(!creditOverflow) {
                if(credits==creditCapacity) {creditOverflow=true;credits=0;}
                else creditAt[(firstCredit+credits++)%creditCapacity]=at;
            }
            if(!creditOverflow)redrawCount=true;
        }
    }
    if(live.finished) setLiveIdleOwnership(false);
    // Make the decision visible only after its display credit is in place.
    // A previous count timestamp can wrap and cannot establish this ordering.
    written.store(pos+1,std::memory_order_release);
}
void pollCarPins() {
    static uint32_t lastService=0;
    const uint32_t now=millis();
    if(lastService && now-lastService>=debounceMs)captureDelayed=true;
    lastService=now;
    // Retain the service name; Gate uses the same timestamped capture service.
    // Use the exact Gate filter: a changed input must persist >50 ms.
    // This retains rejection of a 50 ms interruption at its return edge.
    servicePresentationCapture(debounceMs,applyCapturedSample);
}
// Only the current live state reaches the pins. Even if the task itself was
// delayed, intermediate transitions from historical input never flash the lamps.
void presentCurrentPassage() {
    const uint32_t confirmed=confirmedAt.exchange(0);
    if(confirmed && confirmed==lastFinishedAt) {
        // A dated confirmation at reset may follow the next approach.
        // Update the number without overwriting that vehicle's red arch.
        redrawCount=true;
        if(!live.active())nextLamp=Counted;
    }
    if(nextLamp==Keep && !redrawCount)return;
    if(nextLamp==Red) {
        digitalWrite(greenArchPin,LOW);digitalWrite(redArchPin,HIGH);
        nextLamp=Keep;
        if(!redrawCount)return;
    }
    CounterDisplayLock lock;
    if(redrawCount) {
        display.fillRect(0,40,128,24,BLACK);
        display.setTextSize(2);display.setTextColor(WHITE);display.setCursor(0,40);
        display.printf("Cars: %d",savedBase+int(credits));
    }
    if(nextLamp!=Keep) {
        digitalWrite(redArchPin,LOW);digitalWrite(greenArchPin,HIGH);
    }
    if(redrawCount)display.display();
    redrawCount=false;nextLamp=Keep;
}
void liveTask(void*) {
    for(;;) {
        pollCarPins();
        presentCurrentPassage();
        // ISR history survives a foreground/display pause; lamps show only
        // the final live state after the complete chronological drain.
        vTaskDelay(1);
    }
}
}
bool livePassageStartFailed(){return workerUnavailable;}
bool livePassagesEnabled(){return enabled.load();}
void lockCounterDisplay(){xSemaphoreTakeRecursive(displayMutex,portMAX_DELAY);}
void unlockCounterDisplay(){xSemaphoreGiveRecursive(displayMutex);}
int liveDisplayCount(int saved){CounterDisplayLock lock;return saved+int(credits);}
void syncLiveDetectorSettings(unsigned wait,unsigned alarm){
    alarmMs.store(alarm);
    if(enabled.load())captureWaitSetting(wait);
}
void startLivePassages(const traffic::CarDetector& current,const traffic::CarPins& inputs) {
    static bool attempted=false;
    if(attempted)return;
    attempted=true;
    serviceIdleArchPattern(); // Start the idle clock before handing over both pins.
    live=current;dated=current;
    startPresentationReader(waitDuration);
    if(live.active()) {
        setLiveIdleOwnership(true);
        nextLamp=live.qualified ? Red : Approach;
    }
    previousA=inputs.a;previousB=inputs.b;
    savedBase=totalDailyCars;refreshWindow();
    debounceMs=debounceDelay;minimumMs=minActivationDuration;
    syncLiveDetectorSettings(waitDuration,carCounterTimeout);
    enabled.store(true);
    if(xTaskCreatePinnedToCore(liveTask,"car-passage",4096,nullptr,3,nullptr,1)!=pdPASS) {
        workerUnavailable=true;enabled.store(false);
        Serial.println("Live passage task allocation failed");
    }
}
// Raw telemetry uses a separate cursor. Only a real detector capture loss
// resets ownership; preserve earlier queued decisions and mark the boundary.
void resetLivePassageAfterLoss() {
    live=traffic::CarDetector{};lossPending=true;
    previousA=previousB=alarmSent=false;nextLamp=Approach;
    setLiveIdleOwnership(false);
}
void resetAccountingPassageAfterLoss() {}
namespace {
void reconcileDisplay(bool accepted) {
    CounterDisplayLock lock;
    bool credited=false;
    while(credits && int32_t(settlingAt-creditAt[firstCredit])>=0){
        credited = creditAt[firstCredit] == settlingAt;
        firstCredit=(firstCredit+1)%creditCapacity;
        --credits;
    }
    // Resume forecasts after a display backlog only
    // after both consumers meet at the same accepted crossing.
    if (creditOverflow && accepted && settlingAt==lastFinishedAt) {
        firstCredit=credits=0;
        creditOverflow=false;
    }
    savedBase=totalDailyCars;
    if(accepted && !credited) confirmedAt.store(settlingAt);
}
void datedSample(const Scan& sample) {
    const uint32_t at=sample.at;
    const bool a=sample.levels&1U,b=sample.levels&2U;
    // Reset the timing mirror at the same capture boundary.
    if(sample.levels&8U)dated=traffic::CarDetector{};
    // Reconstruct durations from the same edges. Only the worker can
    // grant a count. The compact queue avoids storing 768 full policies.
    dated.update(a,b,at,minimumMs,sample.wait);
    dated.started=sample.result&1U;
    dated.finished=sample.result&2U;
    dated.accepted=sample.result&4U;
    dated.slowPoll=(sample.levels&4U)!=0;
    settling=dated.finished && dated.accepted;
    if(settling){settlingAt=at;applied=false;}
    consumeLiveSample(at,a,b,dated);
    if(settling && !applied) reconcileDisplay(false);
    settling=false;
}
}
void settleLiveDisplay() {
    if(settling){reconcileDisplay(true);applied=true;}
    else {CounterDisplayLock lock;savedBase=totalDailyCars;}
}
void publishCurrentBeamLevels(bool force) {
    // Single foreground owner. Send one captured sample per service call so
    // an MQTT backlog cannot take over the loop. The accounting and lamp
    // cursors never depend on this cursor or on a successful socket write.
    static bool inSession=false;
    static RawBeamSample sample{};
    static uint32_t last=0, sequence=0, skipped=0, readbacks=0;
    static unsigned pending=0;
    if (!mqttOnline()) { inSession=false; return; }
    // A reconnect runs detectCar() before subscribeDeviceTopics(). Only the
    // latter can start a session. Never publish old offline levels as current.
    if (!force && !inSession) return;
    if (force || !pending) {
        if (!nextRawBeamSample(sample,force)) return;
        const bool resync=force || sample.skippedSlots!=0;
        const unsigned changes=resync ? 3U : (last ^ sample.levels);
        if (!changes) return; // Duplicate interrupt, or an unchanged idle read.
        inSession=true;
        skipped+=sample.skippedSlots;
        if (strcmp(sample.source,"readback")==0) ++readbacks;
        ++sequence;
        pending=changes | 4U;
    }

    // Retain the existing numeric payloads. If any write fails, finish this
    // sample before consuming another. Reconnect supersedes it with a sync.
    if (pending&1U) {
        if (!mqtt_client.publish(MQTT_PUB_BEAM_A_STATE,(sample.levels&1U)?"1":"0",true)) return;
        pending&=~1U;
    }
    if (pending&2U) {
        if (!mqtt_client.publish(MQTT_PUB_BEAM_B_STATE,(sample.levels&2U)?"1":"0",true)) return;
        pending&=~2U;
    }
    // One retained companion record describes the sampled pair. Sequence is
    // per boot. QoS 0 can still lose messages after a successful socket write.
    static const uint32_t bootId=esp_random();
    char payload[192];
    const int used=snprintf(payload,sizeof(payload),
        "{\"bootId\":%lu,\"seq\":%lu,\"uptimeUs\":%llu,\"a\":%u,\"b\":%u,"
        "\"source\":\"%s\",\"skippedSlots\":%lu,\"readbacks\":%lu}",
        static_cast<unsigned long>(bootId),static_cast<unsigned long>(sequence),
        static_cast<unsigned long long>(sample.us),unsigned(sample.levels&1U),
        unsigned((sample.levels>>1)&1U),sample.source,static_cast<unsigned long>(skipped),
        static_cast<unsigned long>(readbacks));
    if (used<=0 || static_cast<size_t>(used)>=sizeof(payload) ||
        !mqtt_client.publish(topic_base_path "/Sensors/beamRaw",payload,true)) return;
    last=sample.levels;
    pending=0;
}
void drainLivePassages() {
    if(dispatching)return;
    dispatching=true;
    {
        CounterDisplayLock lock;
        savedBase=totalDailyCars;
    }
    refreshWindow();
    // Bound each pass to the batch already waiting. Use the recorded
    // sample times for the RTC, even when this loop has been busy.
    const unsigned end=written.load(std::memory_order_acquire);
    unsigned pos=readCount.load(std::memory_order_relaxed);
    while(pos!=end){
        const Scan sample=scans[readSlot];
        readSlot=(readSlot+1)%scanCapacity;
        readCount.store(++pos,std::memory_order_release);
        datedSample(sample);
        clearCountEventTime();
    }
    publishCurrentBeamLevels(false);
    dispatching=false;
}

// The time service must leave queued vehicle decisions on their original clock.
bool recordingDecisionsIdle() {
    return !dispatching && written.load(std::memory_order_acquire)==readCount.load(std::memory_order_acquire);
}
