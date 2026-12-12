#include "traffic/Firmware.h"
#include "traffic/CounterMqttSession.h"
#include "traffic/LivePassage.h"
#include "traffic/JournalProvisioning.h"

// Extracted from the production baseline; behavior fixes are separate changes.


namespace {
bool dailyPending = false, showPending = false;
unsigned long lastLiveRetry = 0;
}

void publishMQTT(const char *topic, const String &message, bool retainFlag) {
    if (!countTopicPublishable(topic)) return;
    const bool online = mqttOnline();
    const bool sent = online && mqtt_client.publish(topic, message.c_str(), retainFlag);
    if (online) start_MqttMillis = millis();
    if (!retainFlag) return;

    // These topics are absolute state. A reset or newer passage supersedes
    // any failed value, so retry from the current counts rather than a FIFO.
    if (strcmp(topic, MQTT_PUB_ENTER_CARS) == 0) dailyPending = !sent;
    if (strcmp(topic, MQTT_PUB_SHOWTOTAL) == 0) showPending = !sent;
}

void retryLiveCountPublish() {
    if (!(dailyPending || showPending)) return;
    const unsigned long now = millis();
    if (now - lastLiveRetry < 250UL || !mqttOnline() || !countsReady()) return;
    lastLiveRetry = now;
    if (dailyPending) publishMQTT(MQTT_PUB_ENTER_CARS, String(totalDailyCars), true);
    if (showPending) publishMQTT(MQTT_PUB_SHOWTOTAL, String(totalShowCars), true);
}

void publishMQTT(const char *topic, const String &message) {
    publishMQTT(topic, message, false);
}







void publishHeartbeatAndCounts() {
    publishMQTT(
        MQTT_PUB_HEARTBEAT,
        String("{\"boot\":\"") + bootTimestamp +
        "\",\"now\":\"" + getRtcTimestamp() +
        "\",\"enter\":" + totalDailyCars +
        ",\"show\":" + totalShowCars +
        ",\"rssi\":" + WiFi.RSSI() +
        "}",
        true
    );
    if (countsReady()) {
        // ---- Retained core counts ----
        publishMQTT(MQTT_PUB_ENTER_CARS, String(totalDailyCars), true);
        publishMQTT(MQTT_PUB_SHOWTOTAL,  String(totalShowCars),  true);
    }
}

void publishDeviceAlarm() {
    publishMQTT(MQTT_PUB_ALARM, carStuckAlarmActive ? "ALARM_ENTER_STUCK" : "CLEAR", true);
}

void publishDeviceDiagnostics(bool reconnecting) {
    publishPassageDebugState();
    publishMQTT(MQTT_PUB_DAYOFMONTH, String(dayOfMonth), true);
    if (reconnecting) publishJournalProvisioningState();
    start_MqttMillis = millis();
}

void publishTimingConfig() {
    // Commands remain HA-owned; expose the actual applied values separately.
    publishConfigState(MQTT_SUB_TOPIC5, String(carCounterTimeout));
    publishConfigState(MQTT_SUB_TOPIC6, String(waitDuration));
}

bool parseCountCorrection(const char* p,uint32_t& value) {
    if (!*p) return false;
    uint32_t n=0;
    while (*p) {
        if (*p<'0' || *p>'9' || n>(2147483647UL-(*p-'0'))/10) return false;
        n=n*10+(*p++-'0');
    }
    value=n;return true;
}

void callback(char* topic, byte* payload, unsigned int length) {
    // Bound stack use and reject embedded NULs/truncated command payloads.
    if (length>180) return;
    char message[181];memcpy(message,payload,length);message[length]='\0';
    if (strlen(message)!=length) return;
    if (handlePassageDebugCommand(topic,message)) return;
    if (String(topic)==String(topic_base_path)+"/Config/ackStorageRecovery") {
        acknowledgeStorageRecovery(message); return;
    }
    if (handleOperatingCommand(topic,message)) return;
    String command(topic);
    if(command==String(topic_base_path)+"/Config/resetDaysRunning") {
        if(acceptDaysRunning(message)) invalidateShowSummaryForDate(officialCountDate());
        return;
    }
    if (command==String(topic_base_path)+"/Config/showStartDate") {
        acceptShowStartDate(String(message));return;
    }
    // Old retained resets, calendar mirrors and individual timing commands
    // are deliberately inert. RTC owns the date; HA owns the full settings transaction.
}

void applyOperatingDetector(int alarmMs,int detectMs) {
    carCounterTimeout=alarmMs;waitDuration=detectMs;
    syncLiveDetectorSettings(detectMs,alarmMs);
}
