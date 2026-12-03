#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include <atomic>

namespace {
StaticSemaphore_t displayStorage;
// Recursive because a foreground refresh can call liveDisplayCount under lock.
SemaphoreHandle_t displayMutex=xSemaphoreCreateRecursiveMutexStatic(&displayStorage);
traffic::PassagePolicy live, dated;
std::atomic<unsigned> alarmMs{60000};
std::atomic<bool> enabled{false};
// Beam tiles represent the present debounced levels, independent of the accounting FIFO.
std::atomic<unsigned> liveLevels{0};
int publishedLevels=-1; // Foreground MQTT owner only.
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
    if(changed) liveLevels.store(unsigned(a) | (unsigned(b)<<1));
    if(live.started)alarmSent=false;
    const bool red=live.qualified && !live.completed;
    const bool alarm=live.active && !live.completed && !alarmSent && at-live.start>=alarmMs.load();
    if(alarm) alarmSent=true;
    if(!changed && !live.started && !live.finished && red==alreadyRed && !alarm)return;

    const bool owns=live.active && (live.qualified || !strcmp(live.reason,"PENDING"));
    setLiveIdleOwnership(owns || live.finished);
    if(live.started && a && !b) nextLamp=Approach;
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
    if(confirmed && confirmed==lastFinishedAt && live.completed && live.accepted) {
        nextLamp=Counted;redrawCount=true;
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
    if(live.active && !live.completed && (live.qualified || !strcmp(live.reason,"PENDING"))) {
        setLiveIdleOwnership(true);
        nextLamp=live.qualified ? Red : Approach;
    }
    previousA=datedA=stableFirstBeamState;previousB=datedB=stableSecondBeamState;
    liveLevels.store(unsigned(previousA) | (unsigned(previousB)<<1));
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
    liveLevels.store(0);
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
    const int levels=static_cast<int>(liveLevels.load());
    if ((!force && levels==publishedLevels) || !livePassagesEnabled() || !mqttOnline()) return;
    // A failed socket write is retried with the latest levels on the next drain.
    const int changed=(force || publishedLevels<0) ? 3 : levels^publishedLevels;
    if ((changed&1) && !mqtt_client.publish(MQTT_PUB_BEAM_A_STATE,(levels&1)?"1":"0",true)) return;
    if ((changed&2) && !mqtt_client.publish(MQTT_PUB_BEAM_B_STATE,(levels&2)?"1":"0",true)) {
        publishedLevels=-1;
        return;
    }
    publishedLevels=levels;
}
void drainLivePassages() {
    if(dispatching)return;
    dispatching=true;
    publishCurrentBeamLevels(false);
    {
        CounterDisplayLock lock;
        savedBase=totalDailyCars;
    }
    refreshWindow();
    serviceBeamCapture(debounceMs,datedSample);
    dispatching=false;
}
