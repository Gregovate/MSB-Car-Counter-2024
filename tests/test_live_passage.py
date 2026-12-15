from pathlib import Path
import sys
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


HOST_STUBS = r'''#pragma once
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>
#include <string>
#include "traffic/LivePassage.h"
#include "traffic/BeamTimeline.h"
constexpr int pdPASS=1,pdTRUE=1,portMAX_DELAY=-1,HIGH=1,LOW=0,WHITE=1,BLACK=0;
constexpr int redArchPin=0,greenArchPin=1;
int pins[2]={0,1},writes=0,totalDailyCars=117,frames=0,shown=117;
uint32_t ticks=100; unsigned waitDuration=500,carCounterTimeout=60000,debounceDelay=50,minActivationDuration=100;
bool stableFirstBeamState=false,stableSecondBeamState=false;
unsigned long millis(){return ticks;}
void digitalWrite(int p,int v){pins[p]=v;++writes;}
struct Screen {
 int buffer=117;
 void fillRect(int,int,int,int,int){} void setTextSize(int){} void setTextColor(int){} void setCursor(int,int){}
 void printf(const char*,int count){buffer=count;}
 void display(){shown=buffer;++frames;}
}display;
struct {void println(const char*){}} Serial;
using StaticSemaphore_t=int;
using SemaphoreHandle_t=int*;
int* xSemaphoreCreateRecursiveMutexStatic(int*p){return p;}
void xSemaphoreTakeRecursive(int*,int){} void xSemaphoreGiveRecursive(int*){}
void vTaskDelay(int){}
int xTaskCreatePinnedToCore(void(*)(void*),const char*,int,void*,int,void*,int){return pdPASS;}
#define MQTT_PUB_BEAM_A_STATE "A"
#define MQTT_PUB_BEAM_B_STATE "B"
bool connected=true;
bool mqttOnline(){return connected;}
uint32_t esp_random(){return 424242;}
struct Client {
 std::vector<int> reports;
 std::vector<std::string> snapshots;
 int failNext=0;
 bool publish(const char* topic,const char* value,bool retained){
   assert(retained);
   if(failNext>0 && --failNext==0)return false;
   if(!strcmp(topic,"counter/Sensors/beamRaw")){snapshots.emplace_back(value);return true;}
   assert(!strcmp(topic,"A") || !strcmp(topic,"B"));
   reports.push_back((topic[0]=='B'?2:0)+(value[0]=='1'));return true;
 }
}mqtt_client;
void serviceIdleArchPattern(){} void setLiveIdleOwnership(bool){}
#define DRAM_ATTR
#define IRAM_ATTR
#define ESP_OK 0
#define ESP_INTR_FLAG_IRAM 1024
#define GPIO_INTR_ANYEDGE 3
using gpio_num_t=int;
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL_ISR(p) ((void)(p))
#define portEXIT_CRITICAL_ISR(p) ((void)(p))
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
int gpio_install_isr_service(int){return 0;}
int gpio_set_intr_type(int,int){return 0;}
int gpio_isr_handler_add(int,void(*)(void*),void*){return 0;}
struct {uint32_t in=0;struct{uint32_t val=0;}in1;}GPIO;
constexpr int firstBeamPin=33,secondBeamPin=32;
int digitalRead(int pin){return (GPIO.in1.val>>(pin-32))&1u;}
void clearCountEventTime();
int64_t esp_timer_get_time(){return uint64_t(ticks)*1000;}
struct DateTime {
 uint32_t epoch;explicit DateTime(uint32_t e=1795453200):epoch(e){}
 uint32_t unixtime(){return epoch;}bool isValid(){return true;}int year(){return 2026;}
};
struct {DateTime now(){return DateTime();}bool lostPower(){return false;}}rtc;
bool rtcReady=true;
int recordingYear(){return 2026;}
#include <string>
struct String:std::string{using std::string::string;String(const std::string&s):std::string(s){}String(uint32_t n):std::string(std::to_string(n)){}};
void publishMQTT(const char*,const String&,bool){}
#define topic_base_path "counter"
void resetBeamDetectorAfterLoss(){}
#include "traffic/BeamCapture.h"
unsigned long liveCountWindowMs(){return 86400000;}
void consumeLiveSample(uint32_t,bool,bool,const traffic::CarDetector& choice){
 if(choice.finished && choice.accepted){++totalDailyCars;settleLiveDisplay();}
}
'''


class LivePassageTest(unittest.TestCase):
    def test_outputs_while_accounting_is_stopped(self):
        self.run_trace()

    def test_stalled_foreground_at_six_cars_per_minute(self):
        self.run_trace(stall_probe=True, spacing=10000)

    def test_stalled_foreground_with_close_pairs(self):
        self.run_trace(stall_probe=True)

    def run_trace(self, stall_probe=False, spacing=1800):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            for sub in ('traffic','driver','soc'):
                (p / sub).mkdir()
            for header in ('driver/gpio.h','soc/gpio_struct.h','esp_intr_alloc.h','esp_timer.h','esp_system.h'):
                (p / header).write_text('')
            (p / 'traffic/Firmware.h').write_text(HOST_STUBS)
            (p / 'test.cpp').write_text('#include "' + str(ROOT / 'src/services/BeamCapture.cpp') + '"\n#include "' + str(ROOT / 'src/services/LivePassage.cpp') + '"\n' + r'''
int main(){
 initializeBeamCapture(33,32);
 startLivePassages({},{});
 publishCurrentBeamLevels(true);
 // Run the fast loop at 1 ms. Accounting deliberately makes no progress
 // during these passes. The arch and display must still operate in order.
 auto poll=[&](uint32_t at,bool a,bool b){
   while(ticks<at){
     pollCarPins();presentCurrentPassage();
     ++ticks;
   }
   unsigned levels=unsigned(a)*2+unsigned(b);
   if(levels!=GPIO.in1.val){GPIO.in1.val=levels;captureEdge(nullptr);}
 };
 auto settle=[&](uint32_t at){
   poll(at,GPIO.in1.val&2,GPIO.in1.val&1);
 };
#ifdef STALL_PROBE
 for(unsigned n=0;n<100;++n){
   const unsigned at=1000+SPACING*n;
   poll(at,true,false);poll(at+220,true,true);
   poll(at+900,false,true);poll(at+1200,false,false);
   settle(at+1260);
   assert(shown==int(118+n) && totalDailyCars==117);
 }
 drainLivePassages();assert(totalDailyCars==217 && liveDisplayCount(totalDailyCars)==217);
 assert(beamCaptureDropped()==0);
 unsigned base=ticks+2000;
 syncLiveDetectorSettings(2000,60000);
 poll(base,true,false);poll(base+210,true,true);poll(base+900,false,true);poll(base+1200,false,false);settle(base+1300);
 syncLiveDetectorSettings(500,60000);
 poll(base+3000,true,false);poll(base+3210,true,true);poll(base+3900,false,true);poll(base+4200,false,false);settle(base+4300);
 drainLivePassages();assert(totalDailyCars==218 && shown==218);
#else
 poll(1000,true,false);poll(1229,true,true);settle(1550);assert(!pins[0]);
 settle(1551);assert(pins[0] && !pins[1] && shown==117);
 poll(1800,false,true);poll(2626,false,false);settle(2677);
 assert(pins[0] && shown==117); // CAR_DETECTED is the next scan
 settle(2678);assert(!pins[0] && pins[1] && shown==118 && frames==1);
 poll(4000,true,false);poll(5000,true,true);settle(5051);
 assert(pins[0] && !pins[1]);
 poll(5100,false,true);settle(75000);assert(pins[0] && shown==118);
 poll(75100,false,false);settle(75152);
 assert(pins[1] && !pins[0] && shown==119 && frames==2 && totalDailyCars==117);
 int before=writes;drainLivePassages();presentCurrentPassage();
 for(int i=0;i<8;++i)publishCurrentBeamLevels(false);
 assert((mqtt_client.reports==std::vector<int>{0,2,1,3,0,2,1,3,0,2}));
 assert(totalDailyCars==119 && liveDisplayCount(totalDailyCars)==119 && writes==before && frames==2);
 // B alone will never count. Even a long B blockage cannot start an A timer.
 poll(76000,false,true);poll(78000,false,false);settle(78100);drainLivePassages();publishCurrentBeamLevels(false);
 assert(shown==119 && totalDailyCars==119 && writes==before);
 poll(79000,true,false);publishCurrentBeamLevels(false);
 assert(mqtt_client.reports.back()==1);
 poll(79200,false,false);settle(79300);publishCurrentBeamLevels(false);
 assert(mqtt_client.reports.back()==0);
#endif
}
''')
            exe = p / 'test'
            subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror',
                            *(['-DSTALL_PROBE', f'-DSPACING={spacing}'] if stall_probe else []),
                            '-I'+str(p), '-I'+str(ROOT/'include'), str(p/'test.cpp'), '-o', str(exe)],check=True)
            subprocess.run([str(exe)],check=True)


if __name__ == '__main__':
    if sys.argv[1:] == ['--stall-probe']:
        try:
            LivePassageTest().run_trace(stall_probe=True)
        except subprocess.CalledProcessError as error:
            sys.exit(error.returncode)
    else:
        unittest.main()
