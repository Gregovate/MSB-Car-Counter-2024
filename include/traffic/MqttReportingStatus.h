#pragma once

// Read-only diagnostics for the web task. Slot 1 is the configured broker. Slot 0 means no attempt yet.
// Attempts and failures count from boot and never touch the SD.
struct MqttReportingStatus {
    const char* state;
    int brokerSlot;
    unsigned long attempts;
    unsigned long failures;
    unsigned long echoTimeouts;
};

MqttReportingStatus mqttReportingStatus();
