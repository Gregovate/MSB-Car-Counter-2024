#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include <atomic>

namespace {
struct Notification {
    traffic::PassagePolicy decision;
    uint32_t at,serial;
    bool a,b,credited,reset;
};
QueueHandle_t notices=nullptr;
StaticSemaphore_t displayStorage;
// Recursive because a foreground refresh can call liveDisplayCount under lock.
SemaphoreHandle_t displayMutex=xSemaphoreCreateRecursiveMutexStatic(&displayStorage);
traffic::PassagePolicy live;
std::atomic<unsigned> waitMs{950},alarmMs{60000};
std::atomic<bool> enabled{false};
// Beam tiles represent the present debounced levels, independent of the accounting FIFO.
std::atomic<unsigned> liveLevels{0};
int publishedLevels=-1; // Foreground MQTT owner only.
unsigned debounceMs,minimumMs;
bool previousA=false,previousB=false,alarmSent=false,dispatching=false;
bool foregroundCredit=false;
enum Lamp { Keep, Approach, Red, Counted };
Lamp nextLamp=Keep;
bool redrawCount=false;
int savedBase=0,outstanding=0;
uint32_t windowStart=0,windowLength=0,passageSerial=0,foregroundSerial=0;
std::atomic<uint32_t> confirmedSerial{0};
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
    live.update(a,b,at,minimumMs,waitMs.load());
    previousA=a;previousB=b;
    if(changed) liveLevels.store(unsigned(a) | (unsigned(b)<<1));
    if(live.started){alarmSent=false;++passageSerial;}
    const bool red=live.qualified && !live.completed;
    const bool alarm=live.active && !live.completed && !alarmSent && at-live.start>=alarmMs.load();
    if(alarm) alarmSent=true;
    if(!changed && !live.started && !live.finished && red==alreadyRed && !alarm)return;

    const bool owns=live.active && (live.qualified || !strcmp(live.reason,"PENDING"));
    setLiveIdleOwnership(owns || live.finished);
    if(live.started && a && !b) nextLamp=Approach;
    if(red && !alreadyRed) nextLamp=Red;
    bool credited=false;
    if(live.finished && live.accepted) {
        CounterDisplayLock lock;
        if(uint32_t(at-windowStart)<windowLength) {
            ++outstanding;
            credited=true;
            redrawCount=true;
            nextLamp=Counted;
        }
    }
    if(live.finished) setLiveIdleOwnership(owns);
    Notification event{live,at,passageSerial,a,b,credited,false};
    // Backpressure preserves ordering and counts if maintenance falls behind.
    xQueueSend(notices,&event,portMAX_DELAY);
}
// Only the current live state reaches the pins. Even if the task itself was
// delayed, intermediate transitions from historical input never flash the lamps.
void presentCurrentPassage() {
    const uint32_t confirmed=confirmedSerial.exchange(0);
    if(confirmed && confirmed==passageSerial && live.completed && live.accepted) {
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
        display.printf("Cars: %d",savedBase+outstanding);
    }
    if(nextLamp!=Keep) {
        digitalWrite(redArchPin,LOW);digitalWrite(greenArchPin,HIGH);
    }
    if(redrawCount)display.display();
    redrawCount=false;nextLamp=Keep;
}
void liveTask(void*) {
    for(;;) {
        serviceBeamCapture(debounceMs,liveSample);
        presentCurrentPassage();
        vTaskDelay(1);
    }
}
}
bool livePassageStartFailed(){return workerUnavailable;}
bool livePassagesEnabled(){return enabled.load();}
void lockCounterDisplay(){xSemaphoreTakeRecursive(displayMutex,portMAX_DELAY);}
void unlockCounterDisplay(){xSemaphoreGiveRecursive(displayMutex);}
int liveDisplayCount(int saved){CounterDisplayLock lock;return saved+outstanding;}
void syncLiveDetectorSettings(unsigned wait,unsigned alarm){waitMs.store(wait);alarmMs.store(alarm);}
void startLivePassages(const traffic::PassagePolicy& current) {
    static bool attempted=false;
    if(attempted)return;
    attempted=true;
    serviceIdleArchPattern(); // Start the idle clock before handing over both pins.
    notices=xQueueCreate(128,sizeof(Notification));
    if(!notices){workerUnavailable=true;Serial.println("Live passage queue allocation failed");return;}
    live=current;
    if(live.active && !live.completed && (live.qualified || !strcmp(live.reason,"PENDING"))) {
        setLiveIdleOwnership(true);
        nextLamp=live.qualified ? Red : Approach;
    }
    previousA=stableFirstBeamState;previousB=stableSecondBeamState;
    liveLevels.store(unsigned(previousA) | (unsigned(previousB)<<1));
    savedBase=totalDailyCars;refreshWindow();
    debounceMs=debounceDelay;minimumMs=minActivationDuration;
    syncLiveDetectorSettings(waitDuration,carCounterTimeout);
    enabled.store(true);
    if(xTaskCreatePinnedToCore(liveTask,"car-passage",4096,nullptr,3,nullptr,1)!=pdPASS) {
        workerUnavailable=true;enabled.store(false);vQueueDelete(notices);notices=nullptr;
        Serial.println("Live passage task allocation failed");
    }
}
void resetLivePassageAfterLoss() {
    live=traffic::PassagePolicy{};nextLamp=Keep;++passageSerial;
    previousA=previousB=alarmSent=false;
    liveLevels.store(0); // Capture reseeds from the pins after overflow.
    setLiveIdleOwnership(false);
    Notification event{};event.reset=true;
    xQueueSend(notices,&event,portMAX_DELAY);
}
void settleLiveDisplay() {
    CounterDisplayLock lock;
    if(foregroundCredit){--outstanding;foregroundCredit=false;}
    else if(foregroundSerial) confirmedSerial.store(foregroundSerial);
    foregroundSerial=0;
    savedBase=totalDailyCars;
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
    Notification event;
    while(xQueueReceive(notices,&event,0)==pdTRUE) {
        publishCurrentBeamLevels(false);
        foregroundCredit=event.credited;
        foregroundSerial=event.decision.finished && event.decision.accepted ? event.serial : 0;
        if(event.reset)resetBeamDetectorAfterLoss();
        else consumeLiveSample(event.at,event.a,event.b,event.decision);
        foregroundSerial=0; // A refused recovery count cannot confirm green.
        settleLiveDisplay();
    }
    clearCountEventTime();
    dispatching=false;
}
