// Run the production foreground reconnect path and its real asynchronous state
// transitions. Only the clock, task dispatcher, sockets and peripherals are fakes.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <queue>
#include <atomic>
#include <cstdint>
#include "traffic/MqttTopics.h"
#include "traffic/DeviceConfig.h"

using String = std::string;
#define String(x) asString(x)
String asString(int n) { return std::to_string(n); }
String asString(const char* s) { return s; }
unsigned long ticks = 0;
unsigned long millis() { return ticks; }
constexpr int WL_CONNECTED=1, WHITE=1, line5=5, line6=6;
struct Wifi {
    bool up=true;
    int status() const { return up; }
    void begin(const char*,const char*) {}
    String SSID() { return "test"; }
    int RSSI() { return -45; }
    Wifi& localIP() { return *this; }
    String toString() { return "test"; }
} WiFi;
struct Multi { void addAP(const char*,const char*) {} } wifiMulti;
struct Display {
    void setTextSize(int) {} void setTextColor(int) {} void setCursor(int,int) {}
    void println(const char*) {} void display() {}
} display;
struct Console {
    void println(const char*) {} template<typename... T> void printf(const char*,T...) {}
} Serial;
constexpr const char* parkHost="192.168.3.20";
constexpr int parkPort=1883;
#ifdef MQTT_PUB_ENTER_CARS
const char* mqtt_Server=parkHost;
int mqtt_Port=parkPort;
const char* mqtt_UserName="test-user";
const char* mqtt_Password="test-password";
#else
struct Profile { const char* server; int port; const char* username; const char* password; };
Profile mqtt_configs[]={{parkHost,parkPort,"test-user","test-password"},{"other.test",1883,"other","unused"}};
int mqtt_servers_count=1;
#endif
bool brokerAvailable=false, allowSubscribe=true;
void (*worker)(void*)=nullptr;
bool rejectTask=false;
constexpr int pdPASS=1;
int xTaskCreate(void(*fn)(void*),const char*,int,void*,int,void*) {
    assert(!worker);
    if (rejectTask) return 0;
    worker=fn;
    return pdPASS;
}
void vTaskDelete(void*) {}
void callback() {}
struct Client {
    bool online=false;
    int bytes=256;
    unsigned attempts=0;
    void setServer(const char* server,int port) {
        assert(!std::strcmp(server,parkHost) && port==parkPort);
    }
    void setCallback(void(*)()) {}
    bool setBufferSize(int n) { bytes=n; return true; }
    int getBufferSize() {return bytes;}
    void setSocketTimeout(int) {}
    bool connect(const char*,const char* name,const char* password) {
        assert(!std::strcmp(name,"test-user") && !std::strcmp(password,"test-password"));
        ++attempts;
        online=brokerAvailable;
        return online;
    }
    bool subscribe(const char*) { return connected() && allowSubscribe; }
    bool publish(const char*,const char*,bool) { return connected(); }
    bool connected() {return online;}
    void disconnect() {online=false;}
    int state() {return connected()?0:-2;}
    void loop() {}
} mqtt_client;
struct Socket { void setReceiveLimit(int) {} } mqttSocket;
int totalDailyCars=0, lastBeamAState=0, lastBeamBState=0;
int snapshots=0, receivedDaily=-1;
String seasonFolder="test-season", bootTimestamp="test-boot";
std::queue<String> publishQueue;
int totalShowCars=4000;
const char FWVersion[]="test-firmware";
struct Clock {int now(){return 0;}} rtc;
int determineSeasonYear(int) {return 2026;}
String occupancyText(){return "unknown";}
void publishEnvironmentState() {}
void publishFirmwareVersion();
void publishWifiTelemetry();
void publishDebugEvent(const char*,const String&,bool) {}
int firmwarePublications=0;
void publishMQTT(const char* topic,const String& value,bool retain=false) {
    if (!std::strcmp(topic,MQTT_PUB_HELLO)) {
        assert(retain && value.find(THIS_MQTT_CLIENT)!=String::npos && value.find(FWVersion)!=String::npos);
    }
    if (!std::strcmp(topic,MQTT_PUB_FIRMWARE)) {
        assert(retain && value==FWVersion);
        ++firmwarePublications;
    }
#ifdef MQTT_PUB_ENTER_CARS
    const auto daily=MQTT_PUB_ENTER_CARS;
#else
    const auto daily=MQTT_PUB_EXIT_CARS;
#endif
    if (!std::strcmp(topic,daily)) {assert(retain); receivedDaily=std::stoi(value);}
}
void publishDebugLog(const String&) {}
void resetPassageDebugConnection() {}
void publishCurrentBeamLevels(bool) {}
void publishJournalProvisioningState() {}
void publishRecordingCalendar() {}
struct CounterDisplayLock { CounterDisplayLock() {} ~CounterDisplayLock() {} };
void KeepMqttAlive() {++snapshots;}
void serviceConnectedBroker();

#include "../src/services/MqttConnection.cpp"
#include "../src/services/NetworkService.cpp"
#include "../src/services/CounterMqttSession.cpp"

void service(unsigned seconds) {
    for (unsigned i=0;i<seconds*10;++i) {
        ticks+=100;
        checkWiFiConnection();
        if (worker) {auto run=worker;worker=nullptr;run(nullptr);}
    }
}
int main(int argc,char** argv) {
    assert(argc==2);
    const std::string scenario=argv[1];
#ifndef MQTT_PUB_ENTER_CARS
    if (scenario=="legacy") {
        // A legacy development profile precedes the confirmed park endpoint.
        std::swap(mqtt_configs[0],mqtt_configs[1]);
        mqtt_servers_count=2;
    }
#endif
    if (scenario=="allocation") rejectTask=true;
    if (scenario=="subscription") allowSubscribe=false;
    if (scenario=="park" || scenario=="legacy") {
        brokerAvailable=true;
        service(20);
        assert(mqttOnline() && snapshots==1 && receivedDaily==0);
        brokerAvailable=false;
        mqtt_client.disconnect();
    }
    unsigned previousSnapshots=snapshots;
    if (scenario=="subscription") brokerAvailable=true;
    service(45);
    assert(!mqttOnline() && snapshots==int(previousSnapshots));
    assert(mqttReportingStatus().failures>=3);
    brokerAvailable=true; allowSubscribe=true; rejectTask=false;
    totalDailyCars=283;
    service(15);
    assert(mqttOnline() && snapshots==int(previousSnapshots+1) && receivedDaily==283);
    assert(firmwarePublications==snapshots);
    auto status=mqttReportingStatus();
    assert(status.brokerSlot==1 && status.attempts==status.failures+snapshots);
    assert(!std::strcmp(status.state,"CONNECTED"));
    WiFi.up=false;
    service(2);
    assert(!std::strcmp(mqttReportingStatus().state,"WAITING_FOR_WIFI"));
    WiFi.up=true;
    service(2);
    assert(!std::strcmp(mqttReportingStatus().state,"CONNECTED"));
    mqtt_client.disconnect(); totalDailyCars=291;
    service(15);
    assert(mqttOnline() && snapshots==int(previousSnapshots+2) && receivedDaily==291);
}
