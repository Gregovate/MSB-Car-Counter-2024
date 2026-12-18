#include "traffic/Firmware.h"
#include "traffic/ParkTime.h"

// Shared implementation: keep identical in both projects (verify_modular.py).
String getRtcTimestamp() {
    if (!rtcReady) return "rtc-not-ready";  // GAL 25-11-22

    DateTime now = rtc.now();

    char buf[32];
    snprintf(buf, sizeof(buf),
             "%04d-%02d-%02d %02d:%02d:%02d",
             now.year(), now.month(), now.day(),
             now.hour(), now.minute(), now.second());

    return String(buf);
}

void SetLocalTime() {
    // Refresh the telemetry sample. The foreground loop owns guarded RTC corrections.
    parkTime::sampleRtc();
}

void resetHourlyCounts() {
    for (int i = 0; i < 24; i++) {
        hourlyCount[i] = 0; // Reset the hourly counts
    }
    // Log the reset
    Serial.println("Hourly counts have been reset.");
    publishMQTT(MQTT_DEBUG_LOG, "Hourly counts reset for the new day.");
}

