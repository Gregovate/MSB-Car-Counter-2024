#include "traffic/Firmware.h"
#include "traffic/PassagePolicy.h"

// Extracted from the production baseline; behavior fixes are separate changes.
void countTheCar() {
    serviceCountState(false); // Apply rollover here. The loop owns periodic SD retries.
    serviceEventReset(); // Apply an armed logical reset before this event increments.
    // A season transition must finish before we change its durable baseline.
    if (productionBlocked() || (!productionActive() && productionDateMatches()))return;
    if (productionActive() && !countEventClockValid()) {
        noteUnqualifiedClock();
        return;
    }
    // Keep the live counter and detector feedback running between shows.
    // Only eligible passages get a vehicle record in the season archive.
    const bool recordPassage = !productionActive() || officialShowNow();
    if (recordPassage) activateTrafficVehicleEvent();
    if (!countEventCanApply()) {
        // Preserve events during recovery without writing zero/fictitious dates.
        if (recordPassage) recordPendingVehicle();
        return;
    }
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

    // The camera's green indication means the count increment succeeded.
    // Do this before synchronous SD/export work can delay visible feedback.
    digitalWrite(redArchPin,LOW);digitalWrite(greenArchPin,HIGH);
    updateDisplay(); // Show this accepted count before MQTT, SD, or the next queued car.

    // Checkpoint immediately after the visible RAM count. The camera and OLED
    // should never wait for flash program/readback or serial output.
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
    publishMQTT(MQTT_PUB_ENTER_CARS, String(totalDailyCars), true);
    publishMQTT(MQTT_PUB_SHOWTOTAL, String(totalShowCars), true);
    publishMQTT(topic, String(hourlyCount[currentHour]), true);
    publishMQTT(MQTT_PUB_TIME,timeBuf);
    // A failed flash commit still needs an immediate independent recovery copy.
    if (!flashSaved) persistCountState();
    queuePassageExports(recordPassage);
    if (!recordPassage) return;

    Serial.print(F("TotalDailyCars after increment: "));
    Serial.println(totalDailyCars);

    // Build the current recording-year log path.
    String enterLogPath = String(seasonFolder) + fileName6;

    // Open file for writing Car Data
    myFile = sdAvailable ? recordingOpen(enterLogPath.c_str(), FILE_APPEND) : File(); // EnterLog.csv in season folder
    if (myFile) {
        // NEW CSV FORMAT:
        // DateTime, TimeToPass_ms, EnterDailyTotal, AB_Follow_ms, TimeBetweenCars_ms

        myFile.print(timeBuf);
        myFile.print(", ");
        myFile.print(timeToPassMS);        // A->B broken -> B clear (set in CAR_DETECTED)
        myFile.print(", ");
        myFile.print(productionActive() ? officialDailyPassages() : totalDailyCars);      // EnterDailyTotal
        myFile.print(", ");
        myFile.print(abFollow_ms);         // A->B follow time (Beam 2 first high)
        myFile.print(", ");
        myFile.println(timeBetweenCars_ms);

        myFile.close();

        Serial.print(F(" Car "));
        Serial.print(totalDailyCars);
        Serial.println(F(" Logged to SD Card."));


    } else {
        Serial.print(F("SD Card: Cannot open the file: "));
        Serial.println(fileName6);
    }
}

namespace {
traffic::PassagePolicy passage;
bool passageDebug=false;
uint32_t passageSequence=0;
int passageCountBefore=0;
String passageStartedLocal;
bool passageAlarmReported=false;
bool passageRedShown=false;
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
    const bool changedA=rawA!=stableFirstBeamState;
    const bool changedB=rawB!=stableSecondBeamState;
    stableFirstBeamState=rawA;stableSecondBeamState=rawB;
    firstBeamState=stableFirstBeamState;secondBeamState=stableSecondBeamState;
    passage.update(firstBeamState,secondBeamState,now,minActivationDuration,waitDuration);
    if(passage.started) {
        clearBeforePassage=now-bothClearAt;
        ++passageSequence;passageCountBefore=totalDailyCars;
        // A forward approach immediately owns the arches, including when the
        // idle pattern happened to have red lit at the first beam.
        if (rawA && !rawB) {
            stopIdleArchPattern();
            digitalWrite(redArchPin,LOW);
            digitalWrite(greenArchPin,HIGH);
        }
        if (!passage.resumedApproach) passageStartedLocal=passageDebug ? passageTimestamp() : String("");
        passageAlarmReported=false;passageRedShown=false;
        firstBeamTripTime=passage.start;
    }
    // Restore the camera-visible qualification indication, before storage/network work.
    if(passage.qualified && !passageRedShown) {
        passageRedShown=true;stopIdleArchPattern();
        digitalWrite(greenArchPin,LOW);digitalWrite(redArchPin,HIGH);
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
            noCarTimer=now;stopIdleArchPattern();
            setTrafficVehicleEvent(now,timeToPassMS,abFollow_ms,passage.bMs,timeBetweenCars_ms,clearBeforePassage);
            countTheCar(); // Green is set only after its dated count increment.
            publishMQTT(MQTT_PUB_BEAM_AB_MS,String(abFollow_ms));
            publishMQTT(MQTT_PUB_BEAM_B_BROKEN_MS,String(passage.bMs));
            publishMQTT(MQTT_PUB_TTP,String(timeToPassMS));
            publishMQTT(MQTT_PUB_BETWEENCARS_MS,String(timeBetweenCars_ms),true);
            if (totalDailyCars!=passageCountBefore) publishMQTT(MQTT_COUNTER_LOG,"Car Counted Successfully!!");
        }
        if(clearAlarm) publishMQTT(MQTT_PUB_ALARM,"CLEAR",true);
    }
    // Apply the local red/green and OLED transition before publishing raw
    // beam status: a broker write on this edge can block the foreground.
    if(changedA) publishMQTT(MQTT_PUB_BEAM_A_STATE,String(rawA),true);
    if(changedB) publishMQTT(MQTT_PUB_BEAM_B_STATE,String(rawB),true);
    if(passage.finished) reportPassage("COMPLETE",totalDailyCars);
    // Compatibility state is observational; unqualified passages do not drive arches.
    currentCarDetectState=passage.active ? (firstBeamState && secondBeamState ? BOTH_BEAMS_HIGH:FIRST_BEAM_HIGH):WAITING_FOR_CAR;
}

// A forward approach owns the arches from A until the passage ends.
// Keep the accepted indication while a qualified vehicle is still on a beam.
bool vehicleArchFeedbackActive() {
    return passage.active && (passage.qualified || strcmp(passage.reason,"PENDING")==0);
}

void detectCar(){serviceBeamCapture(debounceDelay,processBeamSample);}
void resetBeamDetectorAfterLoss(){passage=traffic::PassagePolicy{};}

// Give a moving car priority until B clears. A stopped vehicle must still
// allow the clock, broker and storage to run, so cap each priority interval.
bool passageNeedsPromptService() {
    return passage.active && !passage.completed && millis()-passage.start < 3000UL;
}
