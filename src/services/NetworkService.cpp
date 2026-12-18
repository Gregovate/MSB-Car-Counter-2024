#include "traffic/Firmware.h"
#include "secrets.h"
#include "traffic/DeviceBrokerConfig.h"
#include "traffic/MqttReportingStatus.h"
#include "traffic/CounterMqttSession.h"
#include <atomic>
#include <cstring>
#include <esp_system.h>

// Extracted from the production baseline; behavior fixes are separate changes.
// Register the same five configured APs at the original setup position.
void configureWifiAccessPoints() {
    wifiMulti.addAP(secret_ssid_AP_1, secret_pass_AP_1);
    wifiMulti.addAP(secret_ssid_AP_2, secret_pass_AP_2);
    wifiMulti.addAP(secret_ssid_AP_3, secret_pass_AP_3);
    wifiMulti.addAP(secret_ssid_AP_4, secret_pass_AP_4);
    wifiMulti.addAP(secret_ssid_AP_5, secret_pass_AP_5);
}

void configureAdditionalWifiAccessPoints() {
    // The sixth entry is private, like the original five. A missing half-pair
    // is a compile error rather than silently disabling the requested AP.
#if defined(secret_ssid_AP_6) && defined(secret_pass_AP_6)
    wifiMulti.addAP(secret_ssid_AP_6,secret_pass_AP_6);
#elif defined(secret_ssid_AP_6) || defined(secret_pass_AP_6)
#error "AP 6 requires both secret_ssid_AP_6 and secret_pass_AP_6"
#endif
}

void setup_wifi() {
    static unsigned long lastAttempt=0;
    static unsigned int ap=0;
    static bool started=false;
    if (WiFi.status()==WL_CONNECTED) return;
    if (started && millis()-lastAttempt<15000UL) return;
    started=true;lastAttempt=millis();
    const char* ssids[]={secret_ssid_AP_1,secret_ssid_AP_2,secret_ssid_AP_3,secret_ssid_AP_4,secret_ssid_AP_5
#if defined(secret_ssid_AP_6) && defined(secret_pass_AP_6)
        ,secret_ssid_AP_6
#endif
    };
    const char* passwords[]={secret_pass_AP_1,secret_pass_AP_2,secret_pass_AP_3,secret_pass_AP_4,secret_pass_AP_5
#if defined(secret_ssid_AP_6) && defined(secret_pass_AP_6)
        ,secret_pass_AP_6
#endif
    };
    WiFi.begin(ssids[ap],passwords[ap]);
    ap=(ap+1)%(sizeof(ssids)/sizeof(ssids[0]));
}

namespace {
// Only the main loop selects brokers. HTTP reads cached diagnostics without
// touching PubSubClient while the handshake task owns its socket.
enum class ReportingPhase { Starting, WaitingForWifi, Connecting, Connected, RetryWait, MissingBroker, AwaitingEcho };
std::atomic<ReportingPhase> reportingPhase{ReportingPhase::Starting};

void setReportingPhase(ReportingPhase phase) {
    if (reportingPhase.load(std::memory_order_relaxed) != phase)
        reportingPhase.store(phase, std::memory_order_relaxed);
}
std::atomic<int> attemptedSlot{0}; // One-based, zero until the first attempt.
std::atomic<unsigned long> connectAttempts{0};
std::atomic<unsigned long> failedAttempts{0};
std::atomic<unsigned long> echoTimeouts{0};

// Foreground-owned. A successful QoS 0 write only acknowledges the local socket.
// Mosquitto must route this non-retained message back to this exact session.
constexpr char echoTopic[] = MQTT_PUB_HEARTBEAT "/probe";
constexpr uint32_t probeIntervalMs = 15000;
constexpr uint32_t echoTimeoutMs = 45000;
uint32_t lastProbeAt = 0;
uint32_t probeSequence = 0;
char expectedEcho[18] = {}; // Eight hex digits each for the boot nonce and sequence.

void receiveBrokerMessage(char* topic, uint8_t* payload, unsigned int length) {
    if (std::strcmp(topic, echoTopic) != 0) {
        callback(topic, payload, length);
        return;
    }
    if (expectedEcho[0] && length == sizeof(expectedEcho) - 1 &&
        std::memcmp(payload, expectedEcho, length) == 0) {
        expectedEcho[0] = 0;
        setReportingPhase(ReportingPhase::Connected);
    }
}

void serviceBrokerEcho() {
    const uint32_t now = millis();
    const uint32_t elapsed = now - lastProbeAt;
    if (expectedEcho[0]) {
        if (elapsed < echoTimeoutMs) return;
        ++echoTimeouts;
    } else {
        if (elapsed < probeIntervalMs) return;
        static const uint32_t bootNonce = esp_random();
        snprintf(expectedEcho, sizeof(expectedEcho), "%08lx-%08lx",
                 static_cast<unsigned long>(bootNonce), static_cast<unsigned long>(++probeSequence));
        lastProbeAt = now;
        if (mqtt_client.publish(echoTopic, expectedEcho, false)) return;
    }

    // Only the foreground owns this established socket. Drop it without waiting
    // for broker traffic. The existing handshake retries and sends current counts.
    mqttSocket.stop();
    expectedEcho[0] = 0;
    setReportingPhase(ReportingPhase::RetryWait);
}
}

MqttReportingStatus mqttReportingStatus() {
    static const char* const labels[] = {"STARTING", "WAITING_FOR_WIFI", "CONNECTING", "CONNECTED", "RETRY_WAIT", "BROKER_NOT_CONFIGURED", "AWAITING_BROKER_ECHO"};
    return {labels[static_cast<unsigned>(reportingPhase.load())], attemptedSlot.load(),
            connectAttempts.load(), failedAttempts.load(), echoTimeouts.load()};
}

void publishHello(const char* status, const char* msg, bool retainFlag) {
  char buf[256];

  snprintf(buf, sizeof(buf),
      "{"
        "\"device\":\"%s\","
        "\"status\":\"%s\","
        "\"fw\":\"%s\","
        "\"boot\":\"%s\","
        "\"msg\":\"%s\""
      "}",
      THIS_MQTT_CLIENT,
      status,
      FWVersion,
      bootTimestamp.c_str(),
      msg
  );

  publishMQTT(MQTT_PUB_HELLO, String(buf), retainFlag);
}

void publishReconnectNetworkDiagnostics() {
    publishWifiTelemetry();
    publishDebugEvent("online", "ssid=" + WiFi.SSID() +
                      " rssi=" + String(WiFi.RSSI()) + " ip=" + WiFi.localIP().toString(), true);
}

void subscribeCounterSettings() {
    mqtt_client.subscribe((String(topic_base_path)+"/Config/operatingSettings").c_str());
    mqtt_client.subscribe((String(topic_base_path)+"/Config/countCorrection").c_str());
    mqtt_client.subscribe((String(topic_base_path)+"/Config/ackStorageRecovery").c_str());
    mqtt_client.subscribe((String(topic_base_path)+"/Config/showStartDate").c_str());
}

void MQTTreconnect() {
    // Both counters use exactly one endpoint throughout the boot.
    static const MqttBrokerSettings broker = configuredMqttBroker();
    static bool waitingForResult = false;
    static unsigned long lastAttempt = 0;
    constexpr unsigned long retryIntervalMs = 5000;
    if (WiFi.status() != WL_CONNECTED) return;
    if (!broker.server) {
        setReportingPhase(ReportingPhase::MissingBroker);
        return;
    }
    if (mqttConnectionBusy()) {
        setReportingPhase(ReportingPhase::Connecting);
        return;
    }

    if (waitingForResult) {
        // Consume the result for the same broker that started this handshake.
        // Even an immediately completed worker is consumed on a later pass.
        waitingForResult = false;
        if (pollMqttConnection(broker.username, broker.password)) {
            if (prepareCounterMqttSession() && mqtt_client.subscribe(echoTopic)) {
                expectedEcho[0] = 0;
                lastProbeAt = uint32_t(millis()) - probeIntervalMs; // First proof is due now.
                setReportingPhase(ReportingPhase::AwaitingEcho);
                Serial.printf("Connected to MQTT server: %s:%d\n", broker.server, broker.port);
                displayMqttStatus(true);
                publishHello("online", OTA_Title " ONLINE", true);
                publishCounterReconnectSnapshot();
                return;
            }
            Serial.println("MQTT session setup failed");
            mqtt_client.disconnect();
        } else {
            Serial.printf("MQTT connection failed for %s (rc=%d)\n", broker.server, mqtt_client.state());
        }
        ++failedAttempts;
        setReportingPhase(ReportingPhase::RetryWait);
        displayMqttStatus(false);
        return;
    }

    if (mqttOnline()) return;
    if (millis() - lastAttempt < retryIntervalMs) {
        setReportingPhase(ReportingPhase::RetryWait);
        return;
    }
    lastAttempt = millis();
    attemptedSlot.store(1);
    ++connectAttempts;
    setReportingPhase(ReportingPhase::Connecting);
    if (mqtt_client.getBufferSize() < 1024) mqtt_client.setBufferSize(1024);
    mqtt_client.setSocketTimeout(1);
    mqtt_client.setServer(broker.server, broker.port);
    mqtt_client.setCallback(receiveBrokerMessage);
    Serial.printf("Trying MQTT server: %s:%d\n", broker.server, broker.port);
    mqttSocket.stop(); // Every new attempt starts with a fresh TCP stream.
    waitingForResult = true;
    pollMqttConnection(broker.username, broker.password);
}

void checkWiFiConnection() {
    if (WiFi.status() != WL_CONNECTED) {
        setReportingPhase(ReportingPhase::WaitingForWifi);
        setup_wifi();
        return;
    }
    if (!mqttOnline()) {
        MQTTreconnect();
        return;
    }
    if (reportingPhase.load() == ReportingPhase::WaitingForWifi) {
        expectedEcho[0] = 0;
        lastProbeAt = uint32_t(millis()) - probeIntervalMs;
        setReportingPhase(ReportingPhase::AwaitingEcho);
    }
    serviceConnectedBroker();
}

void serviceConnectedBroker() {
    mqttSocket.setReceiveLimit(mqtt_client.getBufferSize());
    if (mqtt_client.loop()) serviceBrokerEcho();
}

// Retained telemetry uses identical symbols and payloads in both projects.
void publishFirmwareVersion() {
    publishMQTT(MQTT_PUB_FIRMWARE, FWVersion, true);
}

void publishWifiTelemetry() {
    publishMQTT(MQTT_PUB_WIFI_RSSI, String(WiFi.RSSI()), true);
    publishMQTT(MQTT_PUB_WIFI_SSID, WiFi.SSID(), true);
    publishMQTT(MQTT_PUB_WIFI_IP, WiFi.localIP().toString(), true);
}
