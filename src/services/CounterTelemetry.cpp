#include "traffic/Firmware.h"
#include "traffic/CounterMqttSession.h"
#include "traffic/CounterStatus.h"
#include "traffic/ParkTime.h"

namespace {
// The main loop and the successful reconnect use the same publication order.
// Keep current counts ahead of diagnostics and drain beam edges between groups.
void publishCounterTelemetry(bool reconnecting) {
    publishFirmwareVersion();
    publishHeartbeatAndCounts();
    detectCar();
    if (reconnecting) subscribeDeviceTopics();
    if (mqttOnline()) {
        char payload[counterStatusCapacity];
        if (formatCounterStatus(payload, sizeof(payload), true))
            publishMQTT(topic_base_path "/System/status", payload, true);
        // Reuse the packet buffer after the count status has been sent.
        detectCar();
        if (parkTime::formatTimeStatus(payload, sizeof(payload)))
            publishMQTT(topic_base_path "/System/timeStatus", payload, true);
    }
    if (reconnecting) publishReconnectNetworkDiagnostics();
    else publishWifiTelemetry();
    detectCar();
    publishTimingConfig();
    publishOperatingSettings();
    publishDeviceAlarm();
    publishCountHealth();
    detectCar();
    publishRecordingCalendar();
    detectCar();
    publishHourlySnapshot();
    detectCar();
    if (reconnecting) publishEnvironmentState();
    publishDeviceDiagnostics(reconnecting);
}
}

void KeepMqttAlive() {
    publishCounterTelemetry(false);
}

void publishCounterReconnectSnapshot() {
    publishCounterTelemetry(true);
}
