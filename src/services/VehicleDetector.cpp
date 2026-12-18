#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"

// Extracted from the production baseline; behavior fixes are separate changes.
void countTheCar() {
    serviceCountState(false); // Apply rollover here. The loop owns periodic SD retries.
    serviceEventReset(); // Apply an armed logical reset before this event increments.
    // A season transition must finish before we change its durable baseline.
    if (productionBlocked() || (!productionActive() && productionDateMatches()))return;
    if (productionActive() && !countEventClockValid()) {
        // Preserve each qualified crossing with its beam timing. The clock
        // gap still marks the closing report for review.
        activateTrafficVehicleEvent();
        recordPendingVehicle();
        noteUnqualifiedClock();
        return;
    }
    // Keep the live counter and detector feedback running between shows.
    // Only eligible passages get a vehicle record in the season archive.
    const bool recordPassage = !productionActive() || officialShowNow();
    if (!countEventCanApply()) {
        // A missing baseline can also coincide with an off-hours crossing.
        // Keep the event unassigned until its totals can be reconciled.
        activateTrafficVehicleEvent();
        recordPendingVehicle();
        return;
    }
    if (recordPassage) activateTrafficVehicleEvent();
    /* COUNT SUCCESS */

    noCarTimer = millis();

    // RTC snapshot
    DateTime now = countEventTime();

    // Increase count for every car going through car counter regardless of time
    totalDailyCars++;

    // Increment hourly car count
    int currentHour = now.hour();
    hourlyCount[currentHour]++; // Live MQTT buckets include equipment checks at any hour.

    // Increase Show Count only when show is open
    if (recordPassage) recordOfficialVehicle();

    // Reconcile the live OLED increment before checkpointing the dated totals.
    // Replaying this record never writes either lamp or redraws the OLED.
    settleLiveDisplay();

    // Send the accepted entrance total before flash and SD work on this passage.
    publishMQTT(MQTT_PUB_ENTER_CARS, String(totalDailyCars), true);

    const bool flashSaved=commitCountJournal();

    // Build a fresh timestamp string (do NOT use now.toString here)
    char timeBuf[25];
    snprintf(timeBuf, sizeof(timeBuf),
             "%04d-%02d-%02d %02d:%02d:%02d",
             now.year(), now.month(), now.day(),
             now.hour(), now.minute(), now.second());

    // Serial log (no temp/humidity here either if you don't care)
    Serial.print(timeBuf);
    Serial.print(", EnterDailyTotal (before increment) = ");
    Serial.println(totalDailyCars-1);

    // Construct the MQTT topic dynamically
    char topic[60];
    snprintf(topic, sizeof(topic), "%s%02d", MQTT_PUB_CARS_HOURLY, currentHour);

    // Publish the accepted RAM count immediately. SD durability is reported
    // separately; a publication does not claim checkpoint success.
    publishMQTT(MQTT_PUB_SHOWTOTAL, String(totalShowCars), true);
    publishMQTT(topic, String(hourlyCount[currentHour]), true);
    publishMQTT(MQTT_PUB_TIME,timeBuf);
    // A failed flash commit still needs an immediate independent recovery copy.
    if (!flashSaved) persistCountState();
    queuePassageExports(recordPassage);
    if (!recordPassage) return;

    Serial.print(F("TotalDailyCars after increment: "));
    Serial.println(totalDailyCars);

    // One append per eligible passage, regardless of the season file size.
    // Keep the existing field order, spacing and Arduino println line ending.
    char row[128];
    const int length = snprintf(row, sizeof(row), "%s, %lu, %d, %lu, %lu\r\n",
        timeBuf, static_cast<unsigned long>(timeToPassMS),
        productionActive() ? officialDailyPassages() : totalDailyCars,
        static_cast<unsigned long>(abFollow_ms), static_cast<unsigned long>(timeBetweenCars_ms));
    File log = sdAvailable ? recordingOpen(String(seasonFolder) + fileName6, FILE_APPEND) : File();
    const bool complete = log && length > 0 && size_t(length) < sizeof(row) &&
        log.write(reinterpret_cast<const uint8_t*>(row), size_t(length)) == size_t(length);
    if (complete && productionActive()) {
        const uint32_t date=now.year()*10000UL+now.month()*100UL+now.day();
        observePassageAppend(date,log.position(),row,static_cast<size_t>(length));
    }
    log.close();
    if (!complete) {
        Serial.println(F("SD passage log append failed"));
        noteStorageIncident("PASSAGE_APPEND_FAILED");
    }
}

namespace {
traffic::CarDetector passage;
traffic::CarPins initialPins;
bool passageDebug=false;
uint32_t passageSequence=0;
int passageCountBefore=0;
String passageStartedLocal;
bool passageAlarmReported=false;

uint32_t failedPassageSaves=0;

// Use the time of the observed scan even when the foreground drains it later.
String passageTimestamp() {
    if (!countEventClockValid()) return "clock-unavailable";
    const DateTime t = countEventTime();
    char stamp[32]; // Includes the terminator for the RTC accessor ranges.
    snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d",
             t.year(), t.month(), t.day(), t.hour(), t.minute(), t.second());
    return String(stamp);
}

// Separate records with a leading newline so a partial write cannot swallow
// the next valid JSON object. Verify the actual bytes after closing the file.
bool savePassage(const char* message, size_t length, const String& endLocal) {
    if (!sdAvailable) return false;
    String path = String(seasonFolder) + "/PassageDebug-" +
                  (endLocal == "clock-unavailable" ? String("undated") : endLocal.substring(0, 10)) + ".jsonl";
    File file = recordingOpen(path, FILE_APPEND);
    if (!file) return false;
    const size_t previous = file.size();
    bool separated = !previous || file.write(static_cast<uint8_t>('\n')) == 1;
    const size_t offset = previous + (previous ? 1 : 0);
    const bool written = separated &&
        file.write(reinterpret_cast<const uint8_t*>(message), length) == length;
    file.flush();
    file.close();
    if (!written) return false;

    File check = recordingOpen(path, FILE_READ);
    if (!check || check.size() != offset + length || !check.seek(offset)) return false;
    uint8_t block[64];
    for (size_t pos = 0; pos < length;) {
        const size_t n = length - pos < sizeof(block) ? length - pos : sizeof(block);
        if (check.read(block, n) != n || memcmp(block, message + pos, n)) return false;
        pos += n;
    }
    return true;
}

void reportPassage(const char* kind,int after) {
    if(!passageDebug) return;
    const String endLocal = passageTimestamp();
    char message[768];
    const int length = snprintf(message,sizeof(message),
        "{\"event\":%lu,\"kind\":\"%s\",\"boot\":\"%s\",\"startLocal\":\"%s\","
        "\"endLocal\":\"%s\",\"order\":\"%s\",\"decision\":\"%s\",\"reason\":\"%s\","
        "\"aMs\":%lu,\"bMs\":%lu,\"overlapMs\":%lu,\"maxOverlapMs\":%lu,"
        "\"startUpMs\":%lu,\"endUpMs\":%lu,\"followMs\":%lu,\"bGapMs\":%lu,"
        "\"beamMinMs\":%lu,\"detectMs\":%lu,\"before\":%d,\"after\":%d}",
        static_cast<unsigned long>(passageSequence),kind,bootTimestamp.c_str(),passageStartedLocal.c_str(),
        endLocal.c_str(),passage.order,
        passage.finished ? (passage.accepted ? "ACCEPT":"REJECT"):"PENDING",passage.reason,
        static_cast<unsigned long>(passage.aMs),static_cast<unsigned long>(passage.bMs),
        static_cast<unsigned long>(passage.overlapMs),static_cast<unsigned long>(passage.maxOverlap),
        static_cast<unsigned long>(passage.start),static_cast<unsigned long>(passage.last),
        static_cast<unsigned long>(passage.followMs),static_cast<unsigned long>(passage.bGapMs),
        static_cast<unsigned long>(passage.beamMinimum),static_cast<unsigned long>(passage.detectDelay),
        passageCountBefore,after);
    if (passage.finished) {
        if (length < 0 || static_cast<size_t>(length) >= sizeof(message) ||
            !savePassage(message, static_cast<size_t>(length), endLocal)) {
            ++failedPassageSaves;
            Serial.println("Passage Debug: SD save or verification failed");
            if (mqttOnline()) publishMQTT((String(topic_base_path)+"/State/passageDebugSaveFailures").c_str(),
                                          String(failedPassageSaves),true);
        }
    }
    if (!mqttOnline()) return;
    if(mqtt_client.getBufferSize()<1024 && !mqtt_client.setBufferSize(1024)) return;
    publishMQTT((String(topic_base_path)+"/Sensors/passageEvent").c_str(),String(message),false);
}
}

uint32_t passageDebugSaveFailures() { return failedPassageSaves; }

void publishPassageDebugState() {
    publishMQTT((String(topic_base_path)+"/State/passageDebugSaveFailures").c_str(),String(failedPassageSaves),true);
    publishMQTT((String(topic_base_path)+"/State/passageDebug").c_str(),passageDebug ? "ON":"OFF",true);
}
void resetPassageDebugConnection() {
    // PubSubClient does not expose retain flags. Clear old commands BEFORE
    // subscribing so a retained ON cannot silently re-enable a new connection.
    // Keep local recording enabled across broker reconnects.
    publishMQTT((String(topic_base_path)+"/Config/passageDebug").c_str(),"",true);
    publishMQTT((String(topic_base_path)+"/Sensors/passageEvent").c_str(),"",true);
    publishPassageDebugState();
}
bool handlePassageDebugCommand(const char* topic,const char* message) {
    if(String(topic)!=String(topic_base_path)+"/Config/passageDebug") return false;
    if(strcmp(message,"ON")==0) passageDebug=true;
    else if(strcmp(message,"OFF")==0) passageDebug=false;
    else return true;
    if(!passageDebug) publishMQTT((String(topic_base_path)+"/Sensors/passageEvent").c_str(),"",true);
    publishPassageDebugState();
    if(passageDebug) publishMQTT((String(topic_base_path)+"/Sensors/passageEvent").c_str(),
        "{\"event\":0,\"kind\":\"SESSION\",\"decision\":\"WAITING\"}",false);
    return true;
}

namespace {
uint32_t bothClearAt=0,clearBeforePassage=0;
bool wasBothClear=false;

// The foreground owns the trace. The lamp task never waits for a reader.
// Save unusual decisions separately so ordinary arrivals don't immediately
// erase the evidence. All strings below are static firmware literals.
struct TraceRow {
    uint32_t seq,at,highMs;
    int entries;
    const char* note;
    uint16_t delayMs;
    uint8_t levels,phase;
};
constexpr unsigned recentSize=96,exceptionSize=32;
TraceRow recentRows[recentSize]{},exceptionRows[exceptionSize]{};
uint32_t traceSeq=0,exceptionSeq=0;
portMUX_TYPE traceMux=portMUX_INITIALIZER_UNLOCKED;

void rememberPassage(uint32_t at) {
    using Detector=traffic::CarDetector;
    static uint8_t previous=0;
    static Detector::Phase previousPhase=Detector::Waiting;
    const uint8_t levels=passage.a | (passage.b<<1);
    if(levels==previous && passage.phase==previousPhase && !passage.slowPoll)return;
    const bool occupied=passage.active() || passage.finished;
    const bool ignored=!occupied && levels!=0;
    const bool unusual=passage.slowPoll || (passage.finished && !passage.accepted) ||
        (passage.started && passage.resumedApproach) || (ignored && passage.b);
    const char* note=passage.finished ? passage.reason :
        passage.started ? passage.order :
        passage.phase==Detector::BothHigh ? "QUALIFIED" :
        passage.phase==Detector::Detected ? "B_RELEASE" :
        passage.phase==Detector::FirstHigh ? (passage.queuedA ? "QUEUED_A" : "CHECK_A") :
        !levels ? "CLEAR" : !passage.b ? "A_HELD" : passage.a ? "NO_FORWARD_START" :
        passage.recentApproach ? "B_AFTER_A_GAP" : "B_WITHOUT_START";
    const uint32_t high=(passage.a || (previous&1U)) ? at-passage.aSince : 0;
    TraceRow row={0,at,high,totalDailyCars,note,
        static_cast<uint16_t>(occupied ? passage.detectDelay : 0),
        static_cast<uint8_t>(levels | (passage.slowPoll<<2)),
        static_cast<uint8_t>((previousPhase<<2) | passage.phase)};
    previous=levels;
    previousPhase=passage.phase;
    portENTER_CRITICAL(&traceMux);
    row.seq=++traceSeq;
    recentRows[(row.seq-1)%recentSize]=row;
    if(unusual)exceptionRows[exceptionSeq++%exceptionSize]=row;
    portEXIT_CRITICAL(&traceMux);
}
}

bool writePassageTrace(Print& out) {
    static const char columns[]="seq,uptimeMs,entries,A,B,aHighMs,holdMs,prior,phase,pollGap50ms,note\n";
    static const char* const phases[]={"WAIT","CHECK","RED","RELEASE"};
    if(out.write(reinterpret_cast<const uint8_t*>(columns),sizeof(columns)-1)!=sizeof(columns)-1)return false;
    portENTER_CRITICAL(&traceMux);
    const uint32_t end=traceSeq,special=exceptionSeq;
    portEXIT_CRITICAL(&traceMux);
    const uint32_t older=end>recentSize ? end-recentSize : 0;
    // Older exceptions first, then every recent transition exactly once.
    // Copy one row under lock. No formatting or I/O inside the lock.
    for(unsigned group=0;group<2;++group){
        const uint32_t limit=group ? end : special;
        const unsigned size=group ? recentSize : exceptionSize;
        for(uint32_t i=limit>size ? limit-size : 0;i<limit;++i){
            portENTER_CRITICAL(&traceMux);
            const TraceRow row=(group ? recentRows : exceptionRows)[i%size];
            portEXIT_CRITICAL(&traceMux);
            if(row.seq>end)return false; // Writer lapped this request. Retry a fresh snapshot.
            if(!group && row.seq>older)continue;
            char line[144];
            const int n=snprintf(line,sizeof(line),"%lu,%lu,%d,%u,%u,%lu,%u,%s,%s,%u,%s\n",
                static_cast<unsigned long>(row.seq),static_cast<unsigned long>(row.at),row.entries,
                row.levels&1U,(row.levels>>1)&1U,static_cast<unsigned long>(row.highMs),
                unsigned(row.delayMs),phases[row.phase>>2],phases[row.phase&3U],
                (row.levels>>2)&1U,row.note);
            if(n<=0 || size_t(n)>=sizeof(line) ||
               out.write(reinterpret_cast<const uint8_t*>(line),size_t(n))!=size_t(n))return false;
        }
    }
    return true;
}

void processBeamSample(uint32_t now,bool rawA,bool rawB) {
    setCountEventMillis(now);
    const bool previouslyClear=wasBothClear;
    if(!rawA && !rawB && !wasBothClear)bothClearAt=now;
    wasBothClear=!rawA && !rawB;
    stableFirstBeamState=rawA;stableSecondBeamState=rawB;
    firstBeamState=stableFirstBeamState;secondBeamState=stableSecondBeamState;
    if(!livePassagesEnabled()) {
        const bool red=passage.active() && passage.qualified;
        // Gate leaves last at the last active event while idle.
        static uint32_t lastPoll=0;
        passage.slowPoll=lastPoll && now-lastPoll>=debounceDelay;
        lastPoll=now;
        passage.update(firstBeamState,secondBeamState,now,minActivationDuration,waitDuration);
        // A failed worker launch leaves the foreground responsible for the
        // physical lamps as well. Never drive outputs during early setup.
        if(livePassageStartFailed() && (red!=(passage.active() && passage.qualified) || (passage.started && !strcmp(passage.reason,"PENDING")))){
            stopIdleArchPattern();
            digitalWrite(greenArchPin,passage.active() && passage.qualified?LOW:HIGH);
            digitalWrite(redArchPin,passage.active() && passage.qualified?HIGH:LOW);
        }
    }
    if(passage.started) {
        // With A occupied at the preceding B release there was no all-clear
        // interval. The previous car's idle time must not leak into this row.
        // A recovery keeps the clear time before the original approach.
        if(!passage.resumedApproach)clearBeforePassage=previouslyClear ? now-bothClearAt : 0;
        ++passageSequence;passageCountBefore=totalDailyCars;
        // A second A trip can predate the scan that finished X.
        if(passageDebug) setCountEventMillis(passage.start);
        passageStartedLocal=passageDebug ? passageTimestamp() : String("");
        if(passageDebug) setCountEventMillis(now);
        passageAlarmReported=false;
        firstBeamTripTime=passage.start;
    }
    // Alarm reports a blocked passage but never resets it or counts it twice.
    if(passage.blocked(now,carCounterTimeout) && !carStuckAlarmActive && !passageAlarmReported) {
        passageAlarmReported=true;carStuckAlarmActive=true;
        publishMQTT(MQTT_PUB_ALARM,"ALARM_ENTER_STUCK",true);
        if(passage.active()) reportPassage("BLOCKED",totalDailyCars);
    }
    if(!passage.active() && !passage.finished && !rawA && !rawB && carStuckAlarmActive){
        passageAlarmReported=carStuckAlarmActive=false;
        publishMQTT(MQTT_PUB_ALARM,"CLEAR",true);
    }
    if(passage.finished) {
        // Release the physical indication and redraw the count before alarm telemetry.
        const bool clearAlarm=carStuckAlarmActive;
        passageAlarmReported=carStuckAlarmActive=false;
        if(passage.accepted) {
            abFollow_ms=passage.followMs;timeToPassMS=now-passage.start;
            timeBetweenCars_ms=now-lastCarDetectedMillis;
            lastCarDetectedMillis=now;
            // Show count acceptance immediately; synchronous SD verification follows.
            noCarTimer=now;
            setTrafficVehicleEvent(now,timeToPassMS,abFollow_ms,passage.bMs,timeBetweenCars_ms,clearBeforePassage);
            countTheCar();
            publishMQTT(MQTT_PUB_BEAM_AB_MS,String(abFollow_ms));
            publishMQTT(MQTT_PUB_BEAM_B_BROKEN_MS,String(passage.bMs));
            publishMQTT(MQTT_PUB_TTP,String(timeToPassMS));
            publishMQTT(MQTT_PUB_BETWEENCARS_MS,String(timeBetweenCars_ms),true);
            if (totalDailyCars!=passageCountBefore) publishMQTT(MQTT_COUNTER_LOG,"Car Counted Successfully!!");
        }
        if(clearAlarm) publishMQTT(MQTT_PUB_ALARM,"CLEAR",true);
    }
    rememberPassage(now);
    if(passage.finished) reportPassage("COMPLETE",totalDailyCars);
    // Compatibility state is observational; unqualified passages do not drive arches.
    switch(passage.phase){
    case traffic::CarDetector::Waiting: currentCarDetectState=WAITING_FOR_CAR; break;
    case traffic::CarDetector::FirstHigh: currentCarDetectState=FIRST_BEAM_HIGH; break;
    case traffic::CarDetector::BothHigh: currentCarDetectState=BOTH_BEAMS_HIGH; break;
    case traffic::CarDetector::Detected: currentCarDetectState=CAR_DETECTED; break;
    }
}

bool vehicleArchFeedbackActive() {return passage.active();}

void consumeLiveSample(uint32_t now,bool a,bool b,const traffic::CarDetector& decision) {
    passage=decision;
    processBeamSample(now,a,b);
}
void beginLiveDetection(){startLivePassages(passage,initialPins);}
void detectCar(){
    if(livePassagesEnabled()) drainLivePassages();
    else {
        // Use the same level loop during setup or a failed worker launch.
        const uint32_t at=millis();
        const bool first=digitalRead(firstBeamPin);
        const bool second=digitalRead(secondBeamPin);
        initialPins.read(first,second,at,debounceDelay);
        processBeamSample(at,initialPins.a,initialPins.b);
        clearCountEventTime();
        publishCurrentBeamLevels(false);
    }
}
// The live reader handles loss. Raw telemetry cannot reset counting.
void resetBeamDetectorAfterLoss(){}

// Give a moving car priority until B clears. A stopped vehicle must still
// allow the clock, broker and storage to run, so cap each priority interval.
bool passageNeedsPromptService() {
    // Keep the foreground MQTT owner available as well as the lamp task.
    // A parked vehicle releases this priority after the original three-second bound.
    return passage.active() && millis()-passage.start < 3000UL;
}
