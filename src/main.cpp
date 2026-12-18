/*
 * MSB Car Counter — RELEASE CONTROL
 *
 * Before compiling a changed firmware:
 *   1. Add every change below, newest entry first.
 *   2. Update FWVersion below using YYYY.MM.DD.revision in park time.
 *      Start at 1 each day. Keep the description in this changelog.
 * This is the only version value: MQTT, ElegantOTA and diagnostics use it.
 * Older original history is preserved in docs/Firmware_History.md.
 *
 * CHANGELOG — newest first
 * 2026.12.18.6 — Discipline the DS3231 from NTP during quiet minutes and report measured recording offset.
 * 2026.12.18.4 — Save raw recovery evidence before pending-event review and report distinct blockers.
 * 2026.12.18.3 — Retain System/timeStatus with each MQTT heartbeat and reconnect.
 * 2026.12.18.2 — Preserve inherited undated balance across journal cleanup.
 * 2026.12.18.1 — Guard the board role before storage and recover SD holds before opening.
 * 2026.12.17.3 — Add live time servers, RTC fallback and time diagnostics.
 * 2026.12.17.2 — Use Gate PassagePolicy directly with the HA delay.
 *                Arch feedback follows the decision at B release.
 * 2026.12.17.1 — Feed Car from Gate's captured/debounced input timeline.
 *                Preserve continuous A qualification and split-approach recovery.
 *                Account once at captured B release; keep live arch feedback.
 * 2026.12.16.3 — Remember A-first direction across a brief clear gap into B.
 *                Restart the full A hold on return. Keep a bounded RAM trace
 *                of stable levels, decisions and polling pauses for review.
 * 2026.12.16.2 — Match Gate's INPUT mode on both through-beam optocoupler
 *                inputs. Keep the .1 detector, pin order and timing intact.
 * 2026.12.16.1 — Require continuous debounced A, ordered B and a fresh A
 *                per count. Reject split B cycles. Preserve queued vehicles,
 *                report B separation and configure beam pulldowns once.
 * 2026.12.14.3 — Restore 2025 GPIO level polling. Keep a second A trip timed
 *                while X is on B. Test A after every qualified B release. Keep
 *                raw edge reports independent and defer accounting I/O.
 * 2026.12.14.2 — Time a fresh A trip while the prior car is still on B.
 *                Each car needs its own A start and qualified B release.
 *                Recheck GPIO33/32 against the captured pair for both readers.
 *                Keep the existing Home Assistant timing settings.
 * 2026.12.14.1 — Local build. Report raw Car beam changes with timestamps,
 *                sequence and resynchronization evidence. Detector and arch unchanged.
 * 2026.12.12.2 — Automatically clear a missed close after the log, hourly counts,
 *                reports and checkpoints match flash. Keep write failures on hold.
 * 2026.12.12.1 — Preserve the previous day's verified summaries when new settings arrive
 *                before count rollover. Keep journal holds for incomplete or failed writes.
 * 26.12.07.1-review — Apply midnight settings after RTC rollover and identify the file manager tab.
 * 26.12.06.2-review — Verify a closed show against passage files after a reboot.
 * 26.12.06.1-review — Publish paired MQTT diagnostics in a shared order and show the SD hold reason.
 * 26.12.05.3-review — Verify broker round trips and reconnect on silent reporting loss.
 * 26.12.05.2-review — Both counters use one MQTT broker and the same reconnect and telemetry code.
 * 26.12.04.1-review — Clear the approved Dec 4 Car backlog at boot and retain overnight patrol counts.
 * 26.12.03.7-review — Release certified clean days overnight and retain SD failures for inspection.
 * 26.12.03.5-review — Separate arch/display from the accounting cursor; timestamp beam setting changes.
 *                   Bound MQTT socket service, SD archive work and flash retirement; append each CSV row once.
 * 26.12.03.3 — Let the archive worker safely reclaim a full journal after a refused append.
 * 26.12.03.2 — Display scheduled and in-progress SD archiving with a neutral status.
 * 26.12.03.1 — Fix pending-count NVS namespace and preserve SD-only restore faults.
 * 26.12.02.1 — Archive and reclaim the flash journal only from midnight to 6 AM local time.
 * 26.12.01.3 — Publish accepted entrances before flash and retry failed live count writes; send one reconnect heartbeat.
 * 26.12.01.2 — Publish current debounced beam levels and support journaled dailyAdd,1.
 * 26.11.30.7 — Live passage GPIO and OLED feedback independent of archival processing.
 * 26.11.30.6 — Clock the idle arch pattern independently of foreground storage and MQTT.
 * 26.11.30.5 — Service beams during heartbeat and release a stopped car before alarm telemetry.
 * 26.11.30.4 — Size the passage debug timestamp buffer for the RTC fields.
 * 26.11.30.3 — Restore green on A and show the accepted count before flash verification.
 * 26.11.30.2 — Start pending hourly CSV exports only on the scheduled 30-second heartbeat.
 * 26.11.29.1 — Keep the original A deadline across short gaps and prioritize local passage feedback.
 * 26.11.28.6 — Refresh the OLED at each accepted green arch transition.
 * 26.11.28.5 — Combine original A-trip timing, split-passage recovery and verified SD logging.
 * 26.11.28.4 — Recover a short A-only gap before a qualified forward crossing.
 * 26.11.28.1 — Save and verify dated passage diagnostics on SD; report save failures.
 * 26.11.27.3 — Only qualified forward passages interrupt the idle arch pattern.
 *
 * 26.11.27.2 — Restore all-day hourly MQTT counts and isolate production CSV exports.
 *
 * 26.11.27.1 — Restore daytime live passage counts and occupancy for field checks.
 *
 * 26.11.25.5 — 2026-11-25
 *   - Identify this counter in downloaded nightly report filenames.
 * 26.11.25.4 — 2026-11-25
 *   - Explain passage-based hourly peaks and distinguish production session and SD errors.
 * 26.11.25.3 — 2026-11-25
 *   - Match report controls to the Car red and Gate blue file manager colors.
 * 26.11.25.2 — 2026-11-25
 *   - Serve legacy nightly reports in current column order before the next nightly write.
 * 26.11.25.1 — 2026-11-25
 *   - Release the installed 25.12.03.2-modular-test.32 code under the local release date.
 * 25.12.03.2-modular-test.32 — 2026-11-25
 *   - Group nightly hours through After9PM, preserve legacy reports and MQTT order.
 * 25.12.03.2-modular-test.31 — 2026-11-24
 *   - Archive the test season on the accepted date change, qualify passages by HA window,
 *     report dated occupancy and carry forward HA weather-closure day adjustments.
 * 25.12.03.2-modular-test.30 — 2026-11-24
 *   - Normalize String/char-array season paths before shared status formatting.
 *   - Remove unused Arduino-DS3231 dependency; retain RTClib RTC driver.
 *   - Expand Gate date buffers to eliminate truncation warnings.
 * 25.12.03.2-modular-test.29 — 2026-11-24
 *   - Retain completed hourly temperatures and replay them on MQTT reconnect.
 *   - Date each hourly slot; preserve the last 24 completed hours across midnight.
 * 25.12.03.2-modular-test.28 — 2026-11-24
 *   - Preserve Car outdoor temperature sample averages across reboots in NVS.
 *   - Keep saved report temperatures when no new valid average is available.
 *   - Label Gate enclosure temperature as unofficial backup; keep common modules.
 * 25.12.03.2-modular-test.27 — 2026-11-24
 *   - Restore shared daily report views, date selection and copy/print for email.
 *   - Replace deprecated response API; guard post-backup closed-snapshot deletion.
 * 25.12.03.2-modular-test.26 — 2026-11-23
 *   - Serve shared file manager from firmware even when SD is offline.
 *   - Open active season by default; expose read-only journal/capture status.
 *   - Show archive folders and separate routine downloads from maintenance.
 * 25.12.03.2-modular-test.25 — 2026-11-23
 *   - Standardize primary environment topics to Env/temp and hourly/HH.
 *   - Mirror legacy Gate temperature topics for existing HA subscriptions.
 * 25.12.03.2-modular-test.24 — 2026-11-23
 *   - Share identical DHT, environment averaging and show-summary modules.
 *   - Unify health schema, unavailable samples and reconnect/periodic publication.
 * 25.12.03.2-modular-test.23 — 2026-11-23
 *   - Decode bounded DHT22 two's-complement negative-temperature variants.
 *   - Preserve raw diagnostics, standard encoding, counting and journal paths.
 * 25.12.03.2-modular-test.22 — 2026-11-23
 *   - Report raw DHT readings, GPIO and exact rejection reason for sensor failures.
 *   - Preserve existing validation, averaging, detector and journal behavior.
 * 25.12.03.2-modular-test.21 — 2026-11-23
 *   - Provision only the exact inspected legacy image after SHA256 backup checks.
 *   - Preserve verified SD counts and both OTA slots; receipt protects erase resume.
 * 25.12.03.2-modular-test.20 — 2026-11-23
 *   - Inspect rejected journal DATA bytes and preserve a verified SD backup.
 *   - Add read-only diagnostics independent of SD UI; never format unknown data.
 * 25.12.03.2-modular-test.19 — 2026-11-23
 *   - Commit vehicle/reset/correction snapshots to OTA-preserving flash journal.
 *   - Restore without SD; archive immutable timing records with verified bank reuse.
 *   - Capture beam edges in IRAM/DRAM during flash writes; replay debounce by time.
 *   - Report flash, SD and capture-overflow faults on MQTT and OLED.
 * 25.12.03.2-modular-test.18 — 2026-11-23
 *   - Retry startup count restoration after a missing SD becomes available.
 *   - Preserve corrupt checkpoints and live totals; show persistent SD faults.
 * 25.12.03.2-modular-test.17 — 2026-11-22
 *   - Preserve occupied/long passages; publish counts before SD verification.
 *   - Poll beams before and between foreground maintenance operations.
 *   - Keep idle effects off throughout occupied or unresolved passages.
 * 25.12.03.2-modular-test.16 — 2026-11-17
 *   - Restore red for qualified forward passage, green on B-clear acceptance;
 *     update lights before synchronous SD saving and retain reverse lockout.
 *   - Decide once at B-clear; wait for both-clear only to rearm, not to count.

 * 25.12.03.2-modular-test.15 — 2026-11-17
 *   - Require A-before-B, per-beam minimum and continuous overlap qualification;
 *     reject reverse/ambiguous passages until both beams clear, without cooldown.
 *   - Count once after passage clears; blocked alarms preserve stopped passages.
 *   - Only accepted vehicles pause idle arches; rejected beam activity is inert.
 *   - Add HA-controlled MQTT-only passage debugging, OFF on boot/reconnect.

 * 25.12.03.2-modular-test.14 — 2026-11-17
 *   - Enable the 30-second idle arch pattern during daytime/setup, independent
 *     of official show counting; suspend immediately for beams/detection/alarm.
 *   - Restore normal arch outputs before handing control back to detection.
 * 25.12.03.2-modular-test.13 — 2026-11-17
 *   - Publish first valid DHT sample/recovery promptly; use null for unavailable
 *     measurements and separate health diagnostics; retain one-minute read timing.
 *   - Average valid samples by local date/hour; close hours during sensor faults.
 *   - Weight show temperature by valid official-window samples; blank if missing.
 * 25.12.03.2-modular-test.12 — 2026-11-17
 *   - Enlarge calendar and correction date buffers for full RTC component ranges;
 *     remove GCC format-truncation warnings without changing valid date strings.
 * 25.12.03.2-modular-test.11 — 2026-11-17
 *   - Retain settings rejection reason, CSV field, received/accepted dates,
 *     recording year and RTC local timestamp after health recovery.
 *   - Report rejection evidence to serial and MQTT without relaxing validation.
 *   - Use one RTC snapshot for issue-date validation and its diagnostics.
 * 25.12.03.2-modular-test.10 — 2026-11-05
 *   - Coordinate persisted HA schedules/tuning with both counter releases.
 *   - Separate official show buckets from uninterrupted all-day traffic.
 *   - Add conditional extension reporting and verified idempotent summaries.
 *   - Include optional private AP 6 without committing secrets.h.
 *   - Remove WiFi boot wait; preserve .5 counts with versioned checkpoints.
 *   - Use Central daylight-saving rules and current-state MQTT reconnects.
 * 25.12.03.2-modular-test.8 — 2026-11-05
 *   - Share complete hourly JSON and canonical per-hour topic reporting.
 *   - Correct Gate double-slash hourly topics; preserve case-sensitive names.
 *   - Service count retries/date rollover in every main loop, not just events.
 *   - Document the HA naming contract and remaining configuration dependencies.
 * 25.12.03.2-modular-test.7 — 2026-11-05
 *   - Stop publishing firmware timing defaults onto HA command topics.
 *   - Share State-only reporting; acknowledge applied settings and repeat them
 *     on heartbeat without queueing disconnected configuration snapshots.
 *   - Document disabled Car beam command and remaining configuration gaps.
 * 25.12.03.2-modular-test.6 — 2026-11-05
 *   - Repeat the latest hourly-export status on heartbeat in both counters.
 *   - Report skipped/failed exports explicitly; do not replay stale count queues.
 *   - Test late status delivery, retained failures and successful recovery.
 * 25.12.03.2-modular-test.5 — 2026-11-05
 *   - Accept a verified zero legacy daily total with older valid hourly rows.
 *   - Preserve historical rows and reject inconsistent nonzero daily totals.
 *   - Add the exact field migration case and post-migration reboot regression.
 * 25.12.03.2-modular-test.4 — 2026-11-04
 *   - Save each vehicle in a shared verified, dated two-copy SD checkpoint.
 *   - Restore counts before reporting; preserve files when recovery is uncertain.
 *   - Retry failed checkpoints independently of MQTT and report persistence faults.
 *   - Use full-date rollover and persist show-reset markers across reboot.
 *   - Verify hourly CSV replacements and retain the previous complete file.
 * 25.12.03.2-modular-test.3 — 2026-11-04
 *   - Share persistent calendar-year selection; never reopen a prior year for writes.
 *   - Protect historical SD folders from logging and web mutations.
 *   - Derive Black Friday fallback annually; persist valid current-year HA dates.
 *   - Report accepted date separately; reject stale dates and compute pre-show day 0.
 *   - Rotate paths while running; retry network clock sync without rolling year back.
 *   - Restore show total on new-day boot before reconnect reporting.
 *   - Preserve GPIOs, detector timing and manual release control.
 * 25.12.03.2-modular-test.2 — 2026-11-04
 *   - Restore the editable firmware identifier and active changelog to main.cpp.
 *   - Share the identifier through FirmwareVersion.h; no duplicate version value.
 *   - Allow deliberate version edits in preservation checks; keep logic checks.
 *   - Make version-helper text access explicitly UTF-8.
 * 25.12.03.2-modular-test.1 — 2026-11-04
 *   - Extract MQTT, network, web/OTA, temperature, clock, SD, display and detector
 *     services; retain existing counting behavior, pins and topic names.
 *   - Preserve original source history and exclude all licensed OTA source.
 *   - Add preservation/shared-file checks and Windows UTF-8/CRLF fixes.
 *   - Record local builds with licensed ElegantOTAPro 3.1.4; no device upload.
 */
#include "traffic/NightlyCsv.h"
#include "traffic/FirmwareVersion.h"
const char FWVersion[] = "2026.12.18.6";

#include "traffic/Firmware.h"
#include "traffic/ParkTime.h"
#include "traffic/CounterBootGuard.h"
#include "traffic/JournalInspection.h"
#include "traffic/JournalProvisioning.h"
#include "traffic/CarDec4Boot.h"

void setup() {
    Serial.begin(115200);
    // Reject cross-flashes before pins, SD, journal or production session setup.
#ifdef MQTT_PUB_ENTER_CARS
    const auto boardRole=counterBoot::Car;
#else
    const auto boardRole=counterBoot::Gate;
#endif
    if (!counterBoot::allow(boardRole)) {
        Serial.println("BOARD ROLE UNVERIFIED - storage locked; restore correct firmware via USB");
        for (;;) delay(1000);
    }
    // The installed through-beam receivers use the same optocouplers as
    // Gate. Test the same external bias, retaining Car's A=33 and B=32.
    pinMode(firstBeamPin, INPUT);
    pinMode(secondBeamPin, INPUT);
    initializeBeamCapture(firstBeamPin,secondBeamPin);
    initializeProductionSession();
    ElegantOTA.setAutoReboot(true);
    ElegantOTA.setFilesystemMode(false); // Internal data contains the traffic journal; firmware OTA remains enabled.
    Serial.println("Starting Car Counter...");
    lastCarDetectedMillis = millis(); // Synced initial time at boot  //GAL 25-11-25

    //Initialize Display
    display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS);
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setCursor(0, line1);
    display.println("Initializing...");
    display.display();
  
// Set the ESP32 hostname
    if (WiFi.setHostname(THIS_MQTT_CLIENT)) {
        Serial.printf("Hostname set to: %s\n", THIS_MQTT_CLIENT);
    } else {
        Serial.println("Failed to set hostname!");
    }

    // Connect asynchronously; RTC, SD and detection must start without WiFi.
    WiFi.mode(WIFI_STA);

    // Add multiple WiFi APs
    configureWifiAccessPoints();
    configureAdditionalWifiAccessPoints();
    setup_wifi();

    //If RTC not present, stop and check battery
    if (! rtc.begin()) {
        rtcReady = false;
        Serial.println("Could not find RTC! Check circuit.");
        display.clearDisplay();
        display.setTextSize(1);
        display.setTextColor(WHITE);
        display.setCursor(0,line1);
        display.println("Clock DEAD");
        display.display();
        publishMQTT(MQTT_DEBUG_LOG, "ENTER RTC BEGIN FAILED", true);
        } else {
        rtcReady = true;   // GAL 25-11-22
    }

    // The date-scoped cutover runs before the normal journal writer opens.
    serviceCarDec4Boot();
    initializeTrafficJournal();

    // Park time uses a separate worker. Recording remains on the DS3231.
    parkTime::begin();
    initializeRecordingCalendar();
    updateRecordingCalendar();
    serviceCountState();
    DateTime now = rtc.now();

    // Save boot timestamp
    char buf[32];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
            now.year(), now.month(), now.day(),
            now.hour(), now.minute(), now.second());

    // If RTC failed earlier, keep placeholder instead of junk time
    if (rtcReady) {
        bootTimestamp = String(buf);
    } else {
        bootTimestamp = "rtc-not-ready";
    }
    
    // MQTT Reconnection with login credentials
    // Connect after SD restoration so boot defaults are never advertised as totals.

    // Reset alarm state on boot / reconnect so HA never sees stale ALARM
    publishMQTT(MQTT_PUB_ALARM, "CLEAR", true);
    carStuckAlarmActive = false;

    // The MQTT session publishes both GPIOs from a fresh read after connect.
    // Do not queue the detector's boot defaults as physical sensor levels.

    // After initial retained publishes:
    publishTimingConfig();

    // Initialize the arch outputs without reconfiguring the beam inputs.
    pinMode(redArchPin, OUTPUT);
    pinMode(greenArchPin, OUTPUT);
    digitalWrite(redArchPin, HIGH);
    digitalWrite(greenArchPin, HIGH);
    
    // Initialize DHT sensor
    dht.begin();
    Serial.println("DHT22 sensor initialized.");

    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(2);
    display.setCursor(0, line3);
    display.println(" Starting");
    display.println("CarCounter");

    Serial.println  ("Initializing Car Counter");
    Serial.print("Temperature: ");
    Serial.print(tempF);
    Serial.println(" F");
    display.display();
    delay(500); // display Startup
  
    //Initialize SD Card
    // GAL 25-11-18: initSDCard() now calls SD.begin() and will not block on failure
    initSDCard();  // Initialize SD card and ready for Read/Write

    if (sdAvailable) {
        ensureSeasonFolderExists();

        // Ensure /data directory exists (folder, not file)
        if (!SD.exists("/data")) {
            recordingMkdir("/data");
            publishMQTT(MQTT_DEBUG_LOG, "Created /data directory", false);
        }

        // Check and create Required Data files
        checkAndCreateFile(fileName1);
        checkAndCreateFile(fileName2);
        checkAndCreateFile(fileName3);
        checkAndCreateFile(fileName4);
        checkAndCreateFile(fileName6, "DateTime, TimeToPass_ms, EnterDailyTotal, AB_Follow_ms, TimeBetweenCars_ms");
        checkAndCreateFile(fileName7, NightlyCsv::cumulative);
        checkAndCreateFile(fileName8);
        checkAndCreateFile(fileName9);
        // NEW: bucketed summary file (per-hour buckets + daily total + running show total)
        checkAndCreateFile(fileName10, NightlyCsv::buckets);

        // Required Hourly Data Files
        createAndInitializeHourlyFile(fileName5);
     
    } else {
        publishMQTT(MQTT_DEBUG_LOG, "SD init failed - skipping SD file setup", false);
    }


    // Initialize Server
    parkTime::routes();
    setupServer();

    //on reboot, get totals saved on SD Card
    initializeOperatingSettings();
    getSavedValuesOnReboot();  // Update/reset counts based on reboot day
    daysRunning = recordingDaysRunning();
    MQTTreconnect();
    publishRecordingCalendar();

    // ---- Sync retained per-hour MQTT topics to current hourlyCount[] on boot ----
    for (int i = 0; i < 24; i++) {
        char t[80];
        snprintf(t, sizeof(t), "%s%02d", MQTT_PUB_CARS_HOURLY, i);
        publishMQTT(t, String(hourlyCount[i]), true);   // retained
    }

    // Setup MDNS
    if (!MDNS.begin(THIS_MQTT_CLIENT)) {
        Serial.println("Error starting mDNS");
        return;
    }
    delay(1000);
    start_MqttMillis = millis();
}

void loop() {
    beginLiveDetection();
    detectCar(); // Beam sampling precedes all foreground maintenance.
    retryLiveCountPublish();
    if (passageNeedsPromptService()) {
        if (mqttOnline()) serviceConnectedBroker(); // Service the connected broker during a passage.
        serviceIdleArchPattern(); // Keep the normal pattern for unqualified traffic.
        delay(1); // Yield one scheduler tick, then drain again at the top.
        return;
    }
    updateRecordingCalendar();
    // Retry durable saves and roll full dates even when no vehicle arrives.
    serviceCountState();
    detectCar();
    if (passageNeedsPromptService()) return;

    // GAL 25-11-22.4: keepalive on its own clock (not starved by other publishes)
    if (millis() - lastKeepAliveMillis >= (unsigned long)mqttKeepAlive * 1000UL) {
        lastKeepAliveMillis = millis();
        onHourlyCsvHeartbeat();
        KeepMqttAlive();
        detectCar();
        if (passageNeedsPromptService()) return;
    }

    // Run SD health check every 60 seconds GAL 25-11-23.2
    if (millis() - lastSdCheck > 60000UL) {
        lastSdCheck = millis();
        checkSdHealth();
        detectCar();
        if (passageNeedsPromptService()) return;
    }
    DateTime now = parkTime::recordingClockNow();

    currentTimeMinute = now.hour()*60 + now.minute(); // convert time to minutes since midnight

    showTime = officialShowNow();

    readTempandRH(); // Get Temperature and Humidity
    detectCar();
    if (passageNeedsPromptService()) return;

    ElegantOTA.loop();        // Keep OTA Updates Alive

    // The clock has one-second resolution. Accepted counts redraw directly
    // inside countTheCar(), independently of this background refresh.
    static unsigned long lastClockFrame=0;
    if (millis()-lastClockFrame>=1000UL) {
        lastClockFrame=millis();
        updateDisplay();
    }
    detectCar();
    if (passageNeedsPromptService()) return;

    checkWiFiConnection();
    detectCar();
    if (passageNeedsPromptService()) return;

    timeTriggeredEvents();
    detectCar();
    if (passageNeedsPromptService()) return;

    // Let vehicle detection own the outputs as soon as either beam is active.
    serviceIdleArchPattern();
    detectCar();              // Detect cars

    // //Added to kepp mqtt connection alive and periodically publish select values
    // if ((millis() - start_MqttMillis) > (mqttKeepAlive * 1000)) {
    //     KeepMqttAlive();
    // }

    serviceJournalProvisioning();
    if(!journalProvisioningActive())serviceJournalInspection();
    detectCar();
    if (passageNeedsPromptService()) return;
    serviceProductionSession();
    serviceTrafficJournal();
    detectCar();
    if (!passageNeedsPromptService()) servicePassageExports();
}
