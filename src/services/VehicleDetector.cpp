#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include "traffic/PassagePolicy.h"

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
traffic::PassagePolicy passage;
bool passageDebug=false;
uint32_t passageSequence=0;
int passageCountBefore=0;
String passageStartedLocal;
bool passageAlarmReported=false;

uint32_t failedPassageSaves=0;

// Use the time of the captured edge even when the foreground drains it later.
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
        "\"beamMinMs\":%lu,\"detectMs\":%lu,\"before\":%d,\"after\":%d}",
        static_cast<unsigned long>(passageSequence),kind,bootTimestamp.c_str(),passageStartedLocal.c_str(),
        endLocal.c_str(),passage.order,
        passage.finished ? (passage.accepted ? "ACCEPT":"REJECT"):"PENDING",passage.reason,
        static_cast<unsigned long>(passage.aMs),static_cast<unsigned long>(passage.bMs),
        static_cast<unsigned long>(passage.overlapMs),static_cast<unsigned long>(passage.maxOverlap),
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

namespace {uint32_t bothClearAt=0,clearBeforePassage=0;bool wasBothClear=false;}
void processBeamSample(uint32_t now,bool rawA,bool rawB) {
    setCountEventMillis(now);
    if(!rawA && !rawB && !wasBothClear)bothClearAt=now;
    wasBothClear=!rawA && !rawB;
    stableFirstBeamState=rawA;stableSecondBeamState=rawB;
    firstBeamState=stableFirstBeamState;secondBeamState=stableSecondBeamState;
    if(!livePassagesEnabled()) passage.update(firstBeamState,secondBeamState,now,minActivationDuration,waitDuration);
    if(passage.started) {
        // With A occupied at the preceding B release there was no all-clear
        // interval. The previous car's idle time must not leak into this row.
        clearBeforePassage=passage.fromQueuedA ? 0 : now-bothClearAt;
        ++passageSequence;passageCountBefore=totalDailyCars;
        if (!passage.resumedApproach) {
            if(passageDebug && passage.fromQueuedA) setCountEventMillis(passage.start);
            passageStartedLocal=passageDebug ? passageTimestamp() : String("");
            if(passageDebug && passage.fromQueuedA) setCountEventMillis(now);
        }
        passageAlarmReported=false;
        firstBeamTripTime=passage.start;
    }
    // Alarm reports a blocked passage but never resets it or counts it twice.
    if(passage.active && !passage.completed && now-passage.start>=carCounterTimeout && !passageAlarmReported) {
        passageAlarmReported=true;carStuckAlarmActive=true;
        publishMQTT(MQTT_PUB_ALARM,"ALARM_ENTER_STUCK",true);
        reportPassage("BLOCKED",totalDailyCars);
    }
    if(passage.finished) {
        // Release the physical indication and redraw the count before alarm telemetry.
        const bool clearAlarm=carStuckAlarmActive;
        carStuckAlarmActive=false;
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
    if(passage.finished) reportPassage("COMPLETE",totalDailyCars);
    // Compatibility state is observational; unqualified passages do not drive arches.
    currentCarDetectState=passage.active ? (firstBeamState && secondBeamState ? BOTH_BEAMS_HIGH:FIRST_BEAM_HIGH):WAITING_FOR_CAR;
}

// A forward approach owns the arches from A until the passage ends.
// Keep the accepted indication while a qualified vehicle is still on a beam.
bool vehicleArchFeedbackActive() {
    return passage.rearmOnA() ||
           (passage.active && (passage.qualified || strcmp(passage.reason,"PENDING")==0));
}

void consumeLiveSample(uint32_t now,bool a,bool b,const traffic::PassagePolicy& decision) {
    passage=decision;
    processBeamSample(now,a,b);
}
void beginLiveDetection(){startLivePassages(passage);}
void detectCar(){
    if(livePassagesEnabled()) drainLivePassages();
    else {
        serviceBeamCapture(debounceDelay,processBeamSample);
        publishCurrentBeamLevels(false); // Same raw reporting if the lamp task failed.
    }
}
void resetBeamDetectorAfterLoss(){passage=traffic::PassagePolicy{};}

// Give a moving car priority until B clears. A stopped vehicle must still
// allow the clock, broker and storage to run, so cap each priority interval.
bool passageNeedsPromptService() {
    // Keep the foreground MQTT owner available as well as the lamp task.
    // A parked vehicle releases this priority after the original three-second bound.
    return passage.active && !passage.completed && millis()-passage.start < 3000UL;
}
