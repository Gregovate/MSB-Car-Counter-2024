#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include <atomic>
#include <esp_system.h>

namespace {
StaticSemaphore_t displayStorage;
// Recursive because a foreground refresh can call liveDisplayCount under lock.
SemaphoreHandle_t displayMutex=xSemaphoreCreateRecursiveMutexStatic(&displayStorage);
traffic::PassagePolicy live, dated;
std::atomic<unsigned> alarmMs{60000};
std::atomic<bool> enabled{false};
unsigned debounceMs,minimumMs;
bool previousA=false,previousB=false,alarmSent=false,dispatching=false;
bool datedA=false,datedB=false,datedAlarm=false;
// Only unconfirmed OLED credits need storage. Each qualified vehicle requires
// at least two raw transitions, so this covers the entire 2048-edge input ring.
constexpr unsigned creditCapacity=1024;
uint32_t creditAt[creditCapacity]{};
unsigned firstCredit=0,credits=0;
bool haveSettledTime=false,settling=false,applied=false,creditOverflow=false;
uint32_t settledAt=0,settlingAt=0;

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

void liveSample(uint32_t at,bool a,bool b) {
    const bool changed=a!=previousA || b!=previousB;
    const bool alreadyRed=live.qualified && !live.completed;
    live.update(a,b,at,minimumMs,capturedWaitSetting(true));
    previousA=a;previousB=b;
    if(live.started)alarmSent=false;
    const bool red=live.qualified && !live.completed;
    const bool alarm=live.active && !live.completed && !alarmSent && at-live.start>=alarmMs.load();
    if(alarm) alarmSent=true;
    if(!changed && !live.started && !live.finished && red==alreadyRed && !alarm)return;

    const bool owns=live.rearmOnA() ||
                    (live.active && (live.qualified || !strcmp(live.reason,"PENDING")));
    setLiveIdleOwnership(owns || live.finished);
    if(live.started && !live.fromQueuedA && a && !b && owns) nextLamp=Approach;
    if(red && !alreadyRed) nextLamp=Red;
    if(live.finished && live.accepted) {
        CounterDisplayLock lock;
        lastFinishedAt=at;
        if(uint32_t(at-windowStart)<windowLength) {
            nextLamp=Counted;
            const bool settled=haveSettledTime && uint32_t(settledAt-at)<4000000UL;
            if(!settled && !creditOverflow) {
                if(credits==creditCapacity) {creditOverflow=true;credits=0;}
                else creditAt[(firstCredit+credits++)%creditCapacity]=at;
            }
            if(!creditOverflow)redrawCount=true;
        }
    }
    if(live.finished) setLiveIdleOwnership(owns);
}
// Only the current live state reaches the pins. Even if the task itself was
// delayed, intermediate transitions from historical input never flash the lamps.
void presentCurrentPassage() {
    const uint32_t confirmed=confirmedAt.exchange(0);
    if(confirmed && confirmed==lastFinishedAt) {
        // A dated confirmation at reset may follow the next approach.
        // Update the number without overwriting that vehicle's red arch.
        redrawCount=true;
        if((live.completed && live.accepted) || (live.fromQueuedA && !live.qualified))
            nextLamp=Counted;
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
        servicePresentationCapture(debounceMs,liveSample);
        presentCurrentPassage();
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
void startLivePassages(const traffic::PassagePolicy& current) {
    static bool attempted=false;
    if(attempted)return;
    attempted=true;
    serviceIdleArchPattern(); // Start the idle clock before handing over both pins.
    live=current;dated=current;
    startPresentationReader(waitDuration);
    if(live.rearmOnA() || (live.active && (live.qualified || !strcmp(live.reason,"PENDING")))) {
        setLiveIdleOwnership(true);
        nextLamp=live.qualified && !live.completed ? Red : Approach;
    }
    previousA=datedA=stableFirstBeamState;previousB=datedB=stableSecondBeamState;
    savedBase=totalDailyCars;refreshWindow();
    debounceMs=debounceDelay;minimumMs=minActivationDuration;
    syncLiveDetectorSettings(waitDuration,carCounterTimeout);
    enabled.store(true);
    if(xTaskCreatePinnedToCore(liveTask,"car-passage",4096,nullptr,3,nullptr,1)!=pdPASS) {
        workerUnavailable=true;enabled.store(false);
        Serial.println("Live passage task allocation failed");
    }
}
void resetLivePassageAfterLoss() {
    live=traffic::PassagePolicy{};nextLamp=Keep;
    previousA=previousB=alarmSent=false;
    setLiveIdleOwnership(false);
}
void resetAccountingPassageAfterLoss() {
    dated=traffic::PassagePolicy{};datedA=datedB=datedAlarm=false;
    // Recovery review is required after an actual raw input overflow.
    CounterDisplayLock lock;
    creditOverflow=true; credits=0;
}
namespace {
void reconcileDisplay(bool accepted) {
    CounterDisplayLock lock;
    bool credited=false;
    while(credits && int32_t(settlingAt-creditAt[firstCredit])>=0){
        credited = creditAt[firstCredit] == settlingAt;
        firstCredit=(firstCredit+1)%creditCapacity;
        --credits;
    }
    // An overflow remains visible in capture health. Resume forecasts only
    // after both consumers meet at the same accepted crossing.
    if (creditOverflow && accepted && settlingAt==lastFinishedAt) {
        firstCredit=credits=0;
        creditOverflow=false;
    }
    savedBase=totalDailyCars;
    settledAt=settlingAt;haveSettledTime=true;
    if(accepted && !credited) confirmedAt.store(settlingAt);
}
void datedSample(uint32_t at,bool a,bool b) {
    const bool changed = a != datedA || b != datedB;
    const bool wasQualified = dated.qualified && !dated.completed;
    dated.update(a,b,at,minimumMs,capturedWaitSetting(false));
    datedA=a;datedB=b;
    if (dated.started) datedAlarm=false;
    const bool alarm = dated.active && !dated.completed && !datedAlarm && at-dated.start>=alarmMs.load();
    if (alarm) datedAlarm=true;
    const bool qualified = dated.qualified && !dated.completed;
    if (!changed && !dated.started && !dated.finished && qualified==wasQualified && !alarm) return;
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
    serviceBeamCapture(debounceMs,datedSample);
    publishCurrentBeamLevels(false);
    dispatching=false;
}
