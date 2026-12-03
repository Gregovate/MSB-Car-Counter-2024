"""Fault-inject socket writes into the production retained-count publisher."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class LiveCountDelivery(unittest.TestCase):
    def test_failed_write_disconnect_and_reset(self):
        source = (ROOT / 'src/services/MqttService.cpp').read_text()
        start = source.index('namespace {\nbool dailyPending')
        end = source.index('void publishMQTT(const char *topic, const String &message)', start)
        publisher = source[start:end]
        gate = 'MQTT_PUB_EXIT_CARS' in publisher
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / 'counts.cpp'
            cpp.write_text(r"""
#include <cassert>
#include <cstring>
#include <map>
#include <string>
struct String : std::string {
    using std::string::string;
    String(int n) : std::string(std::to_string(n)) {}
};
#define MQTT_PUB_ENTER_CARS "EnterTotal"
#define MQTT_PUB_EXIT_CARS "ExitTotal"
#define MQTT_PUB_INPARK_CARS "InParkCars"
#define MQTT_PUB_SHOWTOTAL "ShowTotal"
unsigned long clockMs=0, start_MqttMillis=0;
int totalDailyCars=325, totalShowCars=4000;
bool online=true, ready=true;
String balance="7";
String occupancyText(){return balance;}
unsigned long millis(){return clockMs;}
bool countsReady(){return ready;}
bool mqttOnline(){return online;}
bool countTopicPublishable(const char*){return ready;}
struct Client {
    int tries=0;
    bool success=false;
    std::map<std::string,std::string> delivered;
    bool publish(const char* topic,const char* value,bool retain){
        assert(retain && online);
        ++tries;
        if(success) delivered[topic]=value;
        return success;
    }
} mqtt_client;
""" + publisher + r"""
int main(){
#ifdef GATE
    const char* daily = MQTT_PUB_EXIT_CARS;
    publishMQTT(MQTT_PUB_INPARK_CARS,balance,true);
#else
    const char* daily = MQTT_PUB_ENTER_CARS;
#endif
    publishMQTT(daily,String(totalDailyCars),true);
    const int attempts=mqtt_client.tries;
    online=false; // The show total first changes while offline.
    publishMQTT(MQTT_PUB_SHOWTOTAL,String(totalShowCars),true);
    clockMs=250; retryLiveCountPublish(); assert(mqtt_client.tries==attempts);
    online=true; ready=false; retryLiveCountPublish(); assert(mqtt_client.tries==attempts);
    ready=true; mqtt_client.success=true;
    totalDailyCars=0; ++totalShowCars; balance="unknown"; // New day/reset supersedes old values.
    retryLiveCountPublish();
    assert(mqtt_client.delivered.at(daily)=="0");
    assert(mqtt_client.delivered.at(MQTT_PUB_SHOWTOTAL)=="4001");
#ifdef GATE
    assert(mqtt_client.delivered.at(MQTT_PUB_INPARK_CARS)=="unknown");
#endif
    auto atRecovery=mqtt_client.tries;
    clockMs+=500; retryLiveCountPublish(); assert(mqtt_client.tries==atRecovery);
    mqtt_client.success=false; publishMQTT(daily,"1",true);
    mqtt_client.success=true; totalDailyCars=2; publishMQTT(daily,"2",true);
    auto atSuccess=mqtt_client.tries;
    clockMs+=500; retryLiveCountPublish();
    assert(mqtt_client.tries==atSuccess && mqtt_client.delivered.at(daily)=="2");
}
""")
            exe = Path(tmp) / 'counts'
            flags = ['-DGATE'] if gate else []
            subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror',
                            *flags, str(cpp), '-o', str(exe)], check=True)
            subprocess.run([exe], check=True)
