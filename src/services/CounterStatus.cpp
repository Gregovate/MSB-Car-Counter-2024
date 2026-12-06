#include "traffic/Firmware.h"
#include "traffic/CounterStatus.h"
#include "traffic/MqttReportingStatus.h"
#ifdef MQTT_PUB_ENTER_CARS
#include "traffic/CarDec4Boot.h"
#else
#include "traffic/GateDec4Season.h"
#endif

// The same snapshot backs HTTP and retained MQTT. Read only current RAM values.
// MQTT must never advertise an unrestored daily/season count as a real zero.
bool formatCounterStatus(char* out, size_t size, bool forMqtt) {
    const auto mqtt = mqttReportingStatus();
    const bool ready = countsReady();
    char daily[16] = "null", season[16] = "null";
    if (ready || !forMqtt) {
        snprintf(daily, sizeof(daily), "%d", totalDailyCars);
        snprintf(season, sizeof(season), "%d", totalShowCars);
    }
    // All strings are firmware identifiers, generated paths or fixed status codes.
    const String folder(seasonFolder);
    const int used = snprintf(out, size,
        "{\"device\":\"%s\",\"firmware\":\"%s\",\"boot\":\"%s\",\"uptimeMs\":%lu,\"seasonFolder\":\"%s\","
        "\"countsReady\":%s,\"daily\":%s,\"show\":%s,"
        "\"mqttState\":\"%s\",\"mqttBrokerSlot\":%d,\"mqttConnectAttempts\":%lu,\"mqttFailedAttempts\":%lu,\"mqttEchoTimeouts\":%lu,"
        "\"sdAvailable\":%s,\"sdRecoveryReason\":\"%s\",\"journalHealth\":\"%s\",\"journalArchive\":\"%s\","
        "\"journalFreeRecords\":%lu,\"beamCaptureHealth\":\"%s\",\"beamCaptureDropped\":%lu}",
        THIS_MQTT_CLIENT, FWVersion, bootTimestamp.c_str(), static_cast<unsigned long>(millis()),
        folder.c_str(), ready ? "true" : "false", daily, season,
        mqtt.state, mqtt.brokerSlot, mqtt.attempts, mqtt.failures, mqtt.echoTimeouts,
        sdAvailable ? "true" : "false", storageCardHealth(""), trafficJournalHealth(),
        trafficJournalArchiveHealth(), static_cast<unsigned long>(trafficJournalFreeRecords()),
        beamCaptureHealth(), static_cast<unsigned long>(beamCaptureDropped()));
    if (used <= 0 || static_cast<size_t>(used) >= size) return false;
    if (forMqtt) return true;

    // Preserve older HTTP clients' extra fields after the common diagnostic fields.
    const size_t tail = static_cast<size_t>(used) - 1;
#ifdef MQTT_PUB_ENTER_CARS
    const int extra = snprintf(out + tail, size - tail, ",\"dec4Cleanup\":\"%s\",\"passageDebugSaveFailures\":%lu}",
                               carDec4BootStatus(), static_cast<unsigned long>(passageDebugSaveFailures()));
#else
    const int extra = snprintf(out + tail, size - tail, ",\"dec4SeasonCorrection\":\"%s\"}", gateDec4SeasonStatus());
#endif
    return extra > 0 && static_cast<size_t>(extra) < size - tail;
}
