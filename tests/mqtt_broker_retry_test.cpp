// Run the production foreground reconnect path and its real asynchronous state
// transitions. Only the clock, task dispatcher, sockets and peripherals are fakes.
#include <cassert>
#include <algorithm>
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
unsigned ordinaryMessages = 0;
void callback(char*, uint8_t*, unsigned int) { ++ordinaryMessages; }
char probeTopic[] = MQTT_PUB_HEARTBEAT "/probe";
String pendingReply;
bool suppressReply = false;
struct Client {
    bool online=false;
    int bytes=256;
    unsigned attempts=0;
    void setServer(const char* server,int port) {
        assert(!std::strcmp(server,parkHost) && port==parkPort);
    }
    using Callback = void(*)(char*, uint8_t*, unsigned int);
    Callback onMessage = nullptr;
    void setCallback(Callback cb) { onMessage = cb; }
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
    bool publish(const char* topic,const char* body,bool retained) {
        if (connected() && !std::strcmp(topic,probeTopic)) {
            assert(!retained);
            pendingReply = body;
        }
        return connected();
    }
    bool connected() {return online;}
    void disconnect() {online=false;}
    int state() {return connected()?0:-2;}
    bool loop() {
        if (connected() && !pendingReply.empty() && !suppressReply) {
            onMessage(probeTopic, reinterpret_cast<uint8_t*>(&pendingReply[0]), pendingReply.size());
            pendingReply.clear();
        }
        return connected();
    }
} mqtt_client;
struct Socket { void setReceiveLimit(int) {} void stop() { mqtt_client.disconnect(); } } mqttSocket;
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
std::vector<String> order;
String lastHeartbeat;
void publishMQTT(const char* topic,const String& value,bool retain=false) {
    order.emplace_back(topic);
    if (!std::strcmp(topic,topic_base_path "/System/timeStatus"))
        assert(retain && value=="clock-snapshot");
    if (!std::strcmp(topic,MQTT_PUB_HEARTBEAT)) { assert(retain);lastHeartbeat=value; }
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
void detectCar() {}
bool formatCounterStatus(char* out,size_t n,bool mqtt) {
    assert(mqtt);return snprintf(out,n,"{}")==2;
}
// Compile each device's real heartbeat and totals publisher into the test.
String getRtcTimestamp(){return "2026-12-06 08:06:50";}
bool countsReady(){return true;}
uint32_t entranceStamp=1234;
int carCounterCars=0, inParkCars=0;
String operator+(const String& s, int number) {return s+std::to_string(number);}
#include "HeartbeatAndCounts.inc"
void publishTimingConfig() {order.emplace_back("timing");}
void publishOperatingSettings() {order.emplace_back("settings");}
void publishDeviceAlarm() {order.emplace_back("alarm");}
void publishCountHealth() {order.emplace_back("storage");}
void publishHourlySnapshot() {order.emplace_back("hours");}
void publishDeviceDiagnostics(bool joining) {if(joining) ++snapshots;}
void serviceConnectedBroker();

#include "../src/services/MqttConnection.cpp"
#include "../src/services/NetworkService.cpp"
#include "../src/services/CounterMqttSession.cpp"
namespace parkTime {
bool formatTimeStatus(char* out,size_t capacity){
    return snprintf(out,capacity,"clock-snapshot")==14;
}
}
#include "../src/services/CounterTelemetry.cpp"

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
    if (scenario=="silent" || scenario=="wrap") {
        if (scenario=="wrap") ticks=UINT32_MAX-30000UL;
        brokerAvailable=true;
        service(8);
        assert(mqttOnline() && snapshots==1 && receivedDaily==0);
        assert(!std::strcmp(mqttReportingStatus().state,"CONNECTED"));
        suppressReply=true;
        service(16);
        String stale=pendingReply;
        assert(!stale.empty());
        totalDailyCars=283;
        // Other traffic and successful writes continue while the proof is missing.
        char configTopic[]="config";
        uint8_t wrong[]="12345678-deadbeef";
        for (int i=0;i<35;++i) {
            mqtt_client.onMessage(configTopic,wrong,sizeof(wrong)-1);
            mqtt_client.onMessage(probeTopic,wrong,sizeof(wrong)-1);
            service(1);
        }
        assert(ordinaryMessages==35 && mqttOnline() && snapshots==1);
        service(14);
        assert(mqttReportingStatus().echoTimeouts==1 && mqttOnline() && snapshots==2);
        assert(receivedDaily==283 && pendingReply!=stale);
        mqtt_client.onMessage(probeTopic,reinterpret_cast<uint8_t*>(&stale[0]),stale.size());
        assert(!std::strcmp(mqttReportingStatus().state,"AWAITING_BROKER_ECHO"));
        suppressReply=false;
        service(120);
        assert(!std::strcmp(mqttReportingStatus().state,"CONNECTED"));
        assert(snapshots==2 && mqttReportingStatus().echoTimeouts==1);
        return 0;
    }
    if (scenario=="order") {
        brokerAvailable=true;service(8);
        const String prefix="{\"boot\":\"test-boot\",\"now\":\"2026-12-06 08:06:50\",";
#ifdef MQTT_PUB_ENTER_CARS
        assert(lastHeartbeat==prefix+"\"enter\":0,\"show\":4000,\"rssi\":-45}");
#else
        assert(lastHeartbeat==prefix+"\"exit\":0,\"entranceStamp\":1234,\"inpark\":null,\"rssi\":-45}");
#endif
        const String fields[]={MQTT_PUB_FIRMWARE, MQTT_PUB_HEARTBEAT, topic_base_path "/System/status",
            topic_base_path "/System/timeStatus", MQTT_PUB_WIFI_RSSI, MQTT_PUB_WIFI_SSID, MQTT_PUB_WIFI_IP, "timing", "settings",
            "alarm", "storage", "hours"};
        for(int pass=0;pass<2;++pass) {
            size_t field=0;
            for(const auto& topic:order) {
                if(field<sizeof(fields)/sizeof(*fields) && topic==fields[field]) ++field;
            }
            assert(field==sizeof(fields)/sizeof(*fields));
            assert(std::count(order.begin(),order.end(),topic_base_path "/System/status")==1);
            assert(std::count(order.begin(),order.end(),topic_base_path "/System/timeStatus")==1);
            order.clear();KeepMqttAlive();
        }
        return 0;
    }
    if (scenario=="allocation") rejectTask=true;
    if (scenario=="subscription") allowSubscribe=false;
    if (scenario=="park" || scenario=="legacy") {
        brokerAvailable=true;
        service(20);
        assert(mqttOnline() && snapshots==1 && receivedDaily==0);
        brokerAvailable=false;
        mqtt_client.disconnect();
    }
    if (scenario=="extended") {
        // Model the full 5h15m park reporting gap, then four setup failures.
        service(5*3600+15*60);
        assert(!mqttOnline() && mqttReportingStatus().attempts>=3700);
        brokerAvailable=true;
        allowSubscribe=false;
        totalDailyCars=283;
        const auto before=mqttReportingStatus().failures;
        service(20);
        assert(!mqttOnline() && mqttReportingStatus().failures>=before+4);
        allowSubscribe=true;
        service(6);
        assert(mqttOnline() && receivedDaily==283 && snapshots==1);
        assert(!std::strcmp(mqttReportingStatus().state,"CONNECTED"));
        return 0;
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
