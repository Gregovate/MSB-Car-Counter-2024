from pathlib import Path
import sys
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class LivePassageTest(unittest.TestCase):
    def test_outputs_while_accounting_is_stopped(self):
        self.run_trace()

    def run_trace(self, stall_probe=False):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p / 'traffic').mkdir()
            (p / 'traffic/Firmware.h').write_text(r'''#pragma once
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>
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
struct MockQueue {size_t width=0,capacity=0;std::deque<std::vector<char>> records;} fifo;
using QueueHandle_t=MockQueue*;
QueueHandle_t xQueueCreate(int count,size_t n){fifo.capacity=count;fifo.width=n;return &fifo;}
void xQueueSend(QueueHandle_t q,void*event,int){
 // A full queue would suspend the firmware producer here. Fail the host test
 // immediately instead of silently granting it more memory than the ESP32.
 if(q->records.size()==q->capacity){
   std::fprintf(stderr,"Car passage task would block: %zu notices, OLED advanced by %d, trace time %u ms\n",
                q->capacity,shown-117,ticks);
   std::exit(1);
 }
 auto bytes=static_cast<char*>(event);
 q->records.emplace_back(bytes,bytes+q->width);
}
int xQueueReceive(QueueHandle_t q,void*event,int){
 if(q->records.empty())return 0;
 memcpy(event,q->records.front().data(),q->width);q->records.pop_front();return 1;
}
void vQueueDelete(QueueHandle_t){}
void vTaskDelay(int){}
int xTaskCreatePinnedToCore(void(*)(void*),const char*,int,void*,int,void*,int){return pdPASS;}
#define MQTT_PUB_BEAM_A_STATE "A"
#define MQTT_PUB_BEAM_B_STATE "B"
bool mqttOnline(){return true;}
struct Client {
 std::vector<int> reports;
 bool publish(const char* topic,const char* value,bool retained){
   assert(retained);reports.push_back((topic[0]=='B'?2:0)+(value[0]=='1'));return true;
 }
}mqtt_client;
void serviceIdleArchPattern(){} void setLiveIdleOwnership(bool){}
void clearCountEventTime(){} void resetBeamDetectorAfterLoss(){}
void serviceBeamCapture(unsigned,void(*)(uint32_t,bool,bool)){}
unsigned long liveCountWindowMs(){return 86400000;}
void consumeLiveSample(uint32_t,bool,bool,const traffic::PassagePolicy& choice){
 if(choice.finished && choice.accepted){++totalDailyCars;settleLiveDisplay();}
}
''')
            (p / 'test.cpp').write_text('#include "' + str(ROOT / 'src/services/LivePassage.cpp') + '"\n' + r'''
int main(){
 startLivePassages(traffic::PassagePolicy{});
 traffic::BeamTimeline timeline;
 auto poll=[&](uint32_t at,bool a,bool b){
   ticks=at;timeline.edge(at,a,b,50,liveSample);timeline.finish(at,50,liveSample);presentCurrentPassage();
 };
#ifdef STALL_PROBE
 // Continue feeding qualified passages with the accounting consumer stopped.
 // Only the producer runs. A blocking send must fail this acceptance probe.
 poll(100,false,false);
 for(unsigned n=0;n<100;++n){
   const unsigned at=1000+1800*n;
   poll(at,true,false);poll(at+51,true,false);
   poll(at+220,true,true);poll(at+271,true,true);poll(at+560,true,true);
   poll(at+900,false,true);poll(at+951,false,true);
   poll(at+1200,false,false);poll(at+1251,false,false);
 }
 assert(shown==217);
 drainLivePassages();assert(totalDailyCars==217);
#else
 // Raw A->B 229 ms; A->B-clear 1626 ms (the camera's 117->118 car).
 // Foreground consumption is stopped throughout both crossings.
 poll(100,false,false);poll(1000,true,false);poll(1051,true,false);
 poll(1229,true,true);poll(1280,true,true);poll(1550,true,true);assert(!pins[0]);
 poll(1551,true,true);assert(pins[0] && !pins[1] && shown==117);
 poll(1800,false,true);poll(1851,false,true);assert(pins[0]);
 poll(2626,false,false);poll(2676,false,false);assert(pins[0]);
 poll(2677,false,false);assert(!pins[0] && pins[1] && shown==118 && frames==1);
 // A has satisfied the delay before B. No extra hold starts at B.
 poll(4000,true,false);poll(4051,true,false);poll(5000,true,true);
 poll(5051,true,true);assert(pins[0] && !pins[1]);
 poll(5100,false,true);poll(5151,false,true);poll(3700000,false,true);
 assert(pins[0] && shown==118);
 poll(3700300,false,false);poll(3700351,false,false);
 assert(pins[1] && !pins[0] && shown==119 && frames==2 && totalDailyCars==117);
 int before=writes;drainLivePassages();presentCurrentPassage();
 assert((mqtt_client.reports==std::vector<int>{0,2})); // Backlog never replays old broken beams.
 assert(totalDailyCars==119 && liveDisplayCount(totalDailyCars)==119 && writes==before && frames==2);
 // A reverse crossing leaves both the live and dated totals alone.
 poll(3800000,false,true);poll(3800051,false,true);poll(3800200,true,true);
 poll(3800251,true,true);poll(3801000,false,false);poll(3801051,false,false);
 drainLivePassages();assert(shown==119 && totalDailyCars==119 && writes==before);
 poll(3810000,true,false);poll(3810051,true,false);
 publishCurrentBeamLevels(false);
 assert(mqtt_client.reports.back()==1);
 poll(3810200,false,false);poll(3810251,false,false);
 publishCurrentBeamLevels(false);
 assert(mqtt_client.reports.back()==0);
#endif

}
''')
            exe = p / 'test'
            subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror',
                            *(['-DSTALL_PROBE'] if stall_probe else []),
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
