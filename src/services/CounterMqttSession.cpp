#include "traffic/Firmware.h"
#include "traffic/CounterMqttSession.h"
#include "traffic/LivePassage.h"
#include "traffic/JournalProvisioning.h"

void displayMqttStatus(bool connected) {
    CounterDisplayLock frame;
    display.setTextSize(1);
    display.setTextColor(WHITE);
    display.setCursor(0, connected ? line5 : line6);
    display.println(connected ? "MQTT Connect" : "MQTT Error");
    display.display();
}

bool prepareCounterMqttSession() {
    return true; // Entrance counting has no prerequisite subscription to the exit counter.
}

void publishCounterReconnectSnapshot() {
    publishCurrentBeamLevels(true); // Replace any retained pre-disconnect beam states.
    publishEnvironmentState();
    publishMQTT(MQTT_PUB_ENTER_CARS, String(totalDailyCars), true);
    publishMQTT(MQTT_PUB_SHOWTOTAL, String(totalShowCars), true);

    publishReconnectNetworkDiagnostics();
    publishFirmwareVersion();

    // Subscribe to necessary topics
    resetPassageDebugConnection();
    mqtt_client.subscribe((String(topic_base_path)+"/Config/passageDebug").c_str());
    mqtt_client.subscribe(MQTT_PUB_HELLO);
    mqtt_client.subscribe(MQTT_SUB_TOPIC1); // Reset Daily Count
    mqtt_client.subscribe(MQTT_SUB_TOPIC2); // Reset Show Count
    mqtt_client.subscribe(MQTT_SUB_TOPIC3); // Reset Day of Month
    if(mqtt_client.publish(MQTT_SUB_TOPIC4,"",true))mqtt_client.subscribe(MQTT_SUB_TOPIC4); // Reset Days Running
    mqtt_client.subscribe(MQTT_SUB_TOPIC5); // Update Car Counter Timeout
    mqtt_client.subscribe(MQTT_SUB_TOPIC6); // Update Sensor Wait Duration
    mqtt_client.subscribe(MQTT_SUB_SHOWSTART); // Set Show Start Time
    mqtt_client.subscribe(MQTT_SUB_SHOWSTARTTIME); // Set Show Start Time Detailed
    mqtt_client.subscribe(MQTT_SUB_SHOWENDTIME); // Set Show End Time Detailed

    subscribeCounterSettings();

    // Log subscriptions
    Serial.println("Subscribed to MQTT topics.");
    publishDebugLog("MQTT connected and topics subscribed.");

    // Flush queued messages now that we're back online
    while (!publishQueue.empty()) publishQueue.pop();
    KeepMqttAlive();
    publishJournalProvisioningState();
    publishRecordingCalendar();
}
