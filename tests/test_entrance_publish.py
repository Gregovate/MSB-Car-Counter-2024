"""Exercise the firmware's retained entrance retry against a failed socket write."""
from pathlib import Path
import subprocess
import tempfile
import unittest


class EntrancePublish(unittest.TestCase):
    def test_retry_uses_current_absolute_total(self):
        source = (Path(__file__).resolve().parents[1] / 'src/services/MqttService.cpp').read_text()
        code = source[source.index('namespace {'):source.index('void publishMQTT(const char *topic, const String &message)')]
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / 'retry.cpp'
            cpp.write_text(r"""
#include <cassert>
#include <cstring>
#include <string>
struct String : std::string {
    using std::string::string;
    String(int n) : std::string(std::to_string(n)) {}
};
const char* MQTT_PUB_ENTER_CARS="EnterTotal";
unsigned long clockMs=0, start_MqttMillis=0;
int totalDailyCars=325;
bool online=true, ready=true;
unsigned long millis(){return clockMs;}
bool countsReady(){return ready;}
bool mqttOnline(){return online;}
bool countTopicPublishable(const char*){return ready;}
struct Client {
    int tries=0;
    bool success=false;
    String sent;
    bool publish(const char*,const char* value,bool retain){
        assert(retain); ++tries; sent=value; return success;
    }
} mqtt_client;
""" + code + r"""
int main(){
    publishMQTT(MQTT_PUB_ENTER_CARS,String(totalDailyCars),true);
    clockMs=249; retryEntrancePublish(); assert(mqtt_client.tries==1);
    clockMs=250; online=false; retryEntrancePublish(); assert(mqtt_client.tries==1);
    online=true; ready=false; retryEntrancePublish(); assert(mqtt_client.tries==1);
    ready=true; totalDailyCars=0; // A reset superseded the original failed send.
    retryEntrancePublish(); assert(mqtt_client.tries==2 && mqtt_client.sent=="0");
    mqtt_client.success=true; ++totalDailyCars;
    publishMQTT(MQTT_PUB_ENTER_CARS,String(totalDailyCars),true);
    clockMs=1000; retryEntrancePublish(); assert(mqtt_client.tries==3 && mqtt_client.sent=="1");
}
""")
            exe = cpp.with_suffix('')
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(exe)], check=True)
            subprocess.run([exe], check=True)
