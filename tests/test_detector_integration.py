from pathlib import Path
import re,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class DetectorIntegration(unittest.TestCase):
    def test_real_detector_and_debug_control(self):
        # Compile the actual detection, debounce, debug and arch services. Count
        # persistence is covered by the existing real count-service suite.
        source=(ROOT/'src/services/VehicleDetector.cpp').read_text()
        source=re.sub(r'void countTheCar\(\) \{.*?^\}', 'void countTheCar(){++totalDailyCars;noCarTimer=millis();}',source,count=1,flags=re.S|re.M)
        header=r'''#pragma once
#include <string>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <cassert>
#include <iostream>
#include "traffic/PassagePolicy.h"
bool livePassagesEnabled(){return false;}
void startLivePassages(const traffic::PassagePolicy&){}
void drainLivePassages(){}
void publishCurrentBeamLevels(bool){}
void clearCountEventTime(){}
#define LOW 0
#define HIGH 1
struct String:std::string {
 using std::string::string;
 String substring(size_t a,size_t b)const{return substr(a,b-a);}
 String(const std::string&s):std::string(s){}
 String(unsigned int n):std::string(std::to_string(n)){}
 String(int n):std::string(std::to_string(n)){}
 String(unsigned long n):std::string(std::to_string(n)){}
};
unsigned long ticks=100;
unsigned long millis(){return ticks;}
int totalDailyCars=26;
unsigned long noCarTimer=0,start_MqttMillis=0,patternModeMillis=0;
unsigned long firstBeamTripTime=0,abFollow_ms=0,timeToPassMS=0,timeBetweenCars_ms=0,lastCarDetectedMillis=0;
unsigned long lastFirstBeamChangeTime=0,lastSecondBeamChangeTime=0,debounceDelay=50,minActivationDuration=100,waitDuration=500,carCounterTimeout=60000;
bool stableFirstBeamState=false,stableSecondBeamState=false,carStuckAlarmActive=false;
int firstBeamState=0,secondBeamState=0;
enum Detector {WAITING_FOR_CAR,FIRST_BEAM_HIGH,BOTH_BEAMS_HIGH,CAR_DETECTED};
Detector currentCarDetectState=WAITING_FOR_CAR;
enum Pattern {INITIAL_OFF,RED_ON,GREEN_ON,BOTH_ON,BOTH_OFF,RED_OFF_GREEN_ON,GREEN_OFF_RED_ON};
Pattern currentPatternState=INITIAL_OFF;
const int firstBeamPin=33,secondBeamPin=32,redArchPin=25,greenArchPin=26;
int pins[40]{};int writes=0;
int digitalRead(int p){return pins[p];}
void digitalWrite(int p,int n){pins[p]=n;++writes;}
struct SerialMock {template<class...T>void printf(const char*,T...){}template<class T>void print(T){}template<class T>void println(T){}} Serial;
struct Record {String topic,payload;bool retained;};
std::vector<Record> messages;
void publishMQTT(const char*t,const String&s,bool r=false){messages.push_back({t,s,r});}
bool online=true;
bool mqttOnline(){return online;}
struct Client {int getBufferSize(){return 256;}bool setBufferSize(int){return true;}} mqtt_client;
const char* seasonFolder="/CC/2026";
#define FILE_APPEND "a"
#define FILE_READ "r"
bool sdAvailable=true, corruptRead=false;
std::string disk, lastPath;
struct File {
 bool ok=true;
 size_t pos=0;
 operator bool()const{return ok;}
 size_t size()const{return disk.size();}
 size_t write(uint8_t c){disk.push_back(c);return 1;}
 size_t write(const uint8_t* p,size_t n){disk.append(reinterpret_cast<const char*>(p),n);return n;}
 void flush(){} void close(){}
 bool seek(size_t n){pos=n;return true;}
 size_t read(uint8_t* p,size_t n){memcpy(p,disk.data()+pos,n);if(corruptRead)p[0]^=1;pos+=n;return n;}
};
File recordingOpen(const String& path,const char*){lastPath=path;return {};}
struct DateTime {
 int year()const{return 2026;} int month()const{return 11;} int day()const{return 28;}
 int hour()const{return 20;} int minute()const{return 23;} int second()const{return 42;}
};
bool countEventClockValid(){return true;}
DateTime countEventTime(){return {};}
String bootTimestamp="2026-11-17 12:00:00";
String getRtcTimestamp(){return "2026-11-17 12:01:00";}
void stopIdleArchPattern();
bool vehicleArchFeedbackActive();
#define topic_base_path "msb/traffic/CarCounter"
#define MQTT_PUB_BEAM_A_STATE "beamA"
#define MQTT_PUB_BEAM_B_STATE "beamB"
#define MQTT_PUB_ALARM "alarm"
#define MQTT_PUB_BEAM_AB_MS "ab"
#define MQTT_PUB_BEAM_B_BROKEN_MS "bms"
#define MQTT_PUB_TTP "ttp"
#define MQTT_PUB_BETWEENCARS_MS "between"
#define MQTT_COUNTER_LOG "log"
'''
        harness=r'''
void sample(int a,int b,unsigned long t){ticks=t;pins[firstBeamPin]=a;pins[secondBeamPin]=b;detectCar();ticks=t+60;detectCar();}
void reverse(unsigned long t){sample(0,1,t);sample(1,1,t+200);sample(1,0,t+1200);sample(0,0,t+1500);}
void forward(unsigned long t){sample(1,0,t);sample(1,1,t+200);sample(0,1,t+1000);sample(0,0,t+1300);}
unsigned events(){unsigned n=0;for(auto&m:messages)if(m.topic=="msb/traffic/CarCounter/Sensors/passageEvent" && m.payload.size() && m.payload.find("SESSION")==std::string::npos) {++n;assert(!m.retained);}return n;}
int main(){
 sample(0,0,100);reverse(1000);reverse(7000);assert(totalDailyCars==26 && events()==0 && noCarTimer==0 && writes==0);
 // OFF is default. Exact ON/OFF commands only, independent of count settings.
 assert(!handlePassageDebugCommand("other","ON"));
 assert(handlePassageDebugCommand("msb/traffic/CarCounter/Config/passageDebug","ON"));assert(passageDebug);
 reverse(14000);assert(totalDailyCars==26 && events()==1 && writes==0);
 auto last=messages.back().payload;assert(last.find("REVERSE_B_FIRST")!=std::string::npos);
 assert(last.find("\"before\":26,\"after\":26")!=std::string::npos);
 // Short A-first walk shows approach green but cannot qualify or count.
 sample(1,0,20000);sample(1,1,20200);sample(0,1,20400);sample(0,0,20499);
 assert(totalDailyCars==26 && writes==0);
 forward(26000);assert(totalDailyCars==27 && noCarTimer>26000 && writes==0);
 forward(32000);assert(totalDailyCars==28); // six seconds apart
 // Count at B-clear even while A is held. A alone cannot repeat a count.
 sample(1,0,36000);sample(1,1,36200);sample(1,1,36800);
 assert(passage.qualified);
 sample(1,0,37200);assert(totalDailyCars==29);
 sample(1,0,37500);assert(totalDailyCars==29);sample(0,0,38000);
 // Both held through stuck timeout: alarm is diagnostic, not a discard/reset.
 sample(1,0,40000);sample(1,1,40200);sample(1,1,102000);
 assert(totalDailyCars==29 && carStuckAlarmActive);
 sample(0,1,103000);sample(0,0,104000);assert(totalDailyCars==30 && !carStuckAlarmActive);
 sample(0,0,105000);assert(totalDailyCars==30);
 unsigned before=events();handlePassageDebugCommand("msb/traffic/CarCounter/Config/passageDebug","OFF");
 forward(110000);assert(totalDailyCars==31 && events()==before);
 handlePassageDebugCommand("msb/traffic/CarCounter/Config/passageDebug","ON");resetPassageDebugConnection();assert(passageDebug);
 assert(messages.back().payload=="ON");
 assert(lastPath=="/CC/2026/PassageDebug-2026-11-28.jsonl");
 assert(disk.find("2026-11-28 20:23:42")!=std::string::npos);
 size_t old=disk.size();
 online=false;reverse(120000);forward(130000);
 assert(disk.substr(old).find("REJECT")!=std::string::npos);
 assert(disk.substr(old).find("ACCEPT")!=std::string::npos);
 sdAvailable=false;reverse(140000);assert(passageDebugSaveFailures()==1);
 sdAvailable=true;corruptRead=true;reverse(150000);assert(passageDebugSaveFailures()==2);
 corruptRead=false;reverse(160000);assert(passageDebugSaveFailures()==2);
 online=true;
 // All raw transitions arrive while foreground storage is stalled.
 unsigned beforeStall=totalDailyCars;
 for(unsigned i=0;i<100;++i){unsigned t=2000000+i*1300;captureForLater(t,1,0);captureForLater(t+200,1,1);captureForLater(t+900,0,1);captureForLater(t+1100,0,0);}
 ticks=2200000;detectCar();assert(totalDailyCars==int(beforeStall+100));
 assert(timeBetweenCars_ms==1300);
 // Exercise the real idle service during a single-beam walk and B-first reverse.
 int unchanged=totalDailyCars;
 sample(0,0,2300000);serviceIdleArchPattern(); // begin cycling
 sample(1,0,2301000);auto n=writes;serviceIdleArchPattern();
 assert(writes==n);sample(0,0,2301300);
 auto idleTimer=noCarTimer;
 sample(0,1,2302000);serviceIdleArchPattern();
 sample(1,1,2302300);sample(1,1,2303200);n=writes;serviceIdleArchPattern();
 assert(writes==n && noCarTimer==idleTimer);
 sample(1,0,2303500);sample(0,0,2303800);assert(totalDailyCars==unchanged);
 // Reconstructed #1140/#1141. Times reproduce recorded durations; the
 // clear interval was not logged. Exercise the real detector and arch writes.
 const unsigned base=2400000;
 auto beam=[&](unsigned t,bool a,bool b){ticks=base+t;processBeamSample(ticks,a,b);};
 totalDailyCars=922;
 beam(0,0,0);beam(1,1,0);beam(462,0,0);beam(463,0,1);
 beam(1151,1,1);
 assert(passage.qualified && passage.followMs==462);
 assert(totalDailyCars==922);
 beam(1311,1,0); // First qualified B clear, with A still blocked.
 assert(totalDailyCars==923);
 beam(1667,1,1);beam(2167,1,1);beam(2936,0,1);beam(3096,0,0);
 assert(totalDailyCars==923); // The same A activation cannot be reused.
 // Two forward cars separated by a single clear millisecond.
 for(unsigned t : {3100U,4001U}){
   beam(t,1,0);beam(t+100,1,1);beam(t+650,0,1);beam(t+900,0,0);
 }
 assert(totalDailyCars==925);
 // A valid isolated A followed by a reverse crossing outside the window.
 beam(5000,1,0);beam(5461,0,0);beam(5562,0,1);beam(5762,1,1);
 beam(6500,1,0);beam(6700,0,0);assert(totalDailyCars==925 && !passage.qualified);
 // X occupies B while Y waits on A. Count X at 9100, Y at 9500.
 // Only 400 ms pass between B releases. Y has held A since 8200.
 beam(7000,1,0);beam(7250,1,1);beam(7800,0,1);beam(8200,1,1);
 assert(totalDailyCars==925 && passage.qualified);
 beam(9100,1,0);assert(totalDailyCars==926 && passage.rearmOnA());
 beam(9200,1,1);assert(passage.qualified && totalDailyCars==926);
 beam(9400,0,1);beam(9500,0,0);assert(totalDailyCars==927);
 assert(passage.fromQueuedA && clearBeforePassage==0 && timeToPassMS==1300 && abFollow_ms==1000);
 assert(disk.find("A_RETRIGGER_THEN_B")!=std::string::npos);
 int baseline=totalDailyCars;
 sample(1,0,3400000);sample(1,1,3400200);sample(0,1,3400400);sample(0,0,3400600);
 assert(totalDailyCars==baseline+1);
 // November 27, 17:12:51. Replay the reported edge offsets through debounce.
 // Drain after the passage to exercise capture while foreground work is stalled.
 handlePassageDebugCommand("msb/traffic/CarCounter/Config/passageDebug","ON");
 unsigned eventsBeforeReplay=events();
 const unsigned t=3500000;
 captureForLater(t,1,0);
 captureForLater(t+345,1,1);
 captureForLater(t+399,1,0);
 captureForLater(t+611,1,1);
 captureForLater(t+2444,0,1);
 captureForLater(t+2847,0,0);
 ticks=t+3000;detectCar();
 assert(totalDailyCars==baseline+2 && abFollow_ms==345 && timeToPassMS==2847);
 assert(events()==eventsBeforeReplay+1 && messages.back().payload.find("ACCEPTED_FORWARD")!=std::string::npos);
 // Raw B falling after the A deadline should show red while B-clear
 // still debounces. Capture one entire approach without an intervening poll.
 traffic::BeamTimeline front;
 unsigned physical=3900000;
 front.edge(physical,false,false,50,processBeamSample);
 front.edge(physical+100,true,false,50,processBeamSample);
 front.edge(physical+300,true,true,50,processBeamSample);
 int atApproach=totalDailyCars;
 front.edge(physical+800,false,false,50,processBeamSample);
 assert(passage.qualified && totalDailyCars==atApproach);
 front.finish(physical+851,50,processBeamSample);
 assert(totalDailyCars==atApproach+1);
 // First sample after the qualification deadline can itself be B-clear.
 // Historical notifications must never write the live arch pins.
 unsigned late=4000000;
 processBeamSample(late,false,false);
 processBeamSample(late+1,true,false);
 processBeamSample(late+150,true,true);
 auto beforeClear=writes;
 processBeamSample(late+800,false,false);
 assert(writes==beforeClear);
 // A has cleared. A stopped car holds red until the eventual B release.
 handlePassageDebugCommand("msb/traffic/CarCounter/Config/passageDebug","OFF");
 const int stoppedBaseline=totalDailyCars;
 sample(1,0,5000000);sample(1,1,5000700);sample(0,1,5001000);
 sample(0,1,5059900);assert(!carStuckAlarmActive);
 sample(0,1,5060100);assert(carStuckAlarmActive);
 sample(0,1,8600000);serviceIdleArchPattern();
 assert(carStuckAlarmActive && totalDailyCars==stoppedBaseline);
 sample(0,0,8600200);sample(0,0,8600900);
 assert(!carStuckAlarmActive && totalDailyCars==stoppedBaseline+1);
 // December timer starts at A. B before the deadline waits the remainder;
 // B after the deadline turns red on its first stable sample.
 waitDuration=950;
 const int decemberBaseline=totalDailyCars;
 processBeamSample(9000000,true,false);
 processBeamSample(9000600,true,true);
 processBeamSample(9000949,true,true);assert(!passage.qualified);
 processBeamSample(9000950,true,true);assert(passage.qualified);
 processBeamSample(9001100,false,true);assert(totalDailyCars==decemberBaseline);
 processBeamSample(9001200,false,false);assert(totalDailyCars==decemberBaseline+1);
 processBeamSample(9010000,true,false);
 processBeamSample(9011000,true,true);assert(passage.qualified);
 processBeamSample(9011100,false,true);
 processBeamSample(9011200,false,false);assert(totalDailyCars==decemberBaseline+2);
 std::cout<<"PASS: actual debounce/direction/count callback, reverse pair, walkers, six-second cars, stopped car, debug ON/OFF/reconnect and arch ownership\n";
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp);(p/'traffic').mkdir();(p/'traffic/Firmware.h').write_text(header+'\n#define BEAM_TEST_A firstBeamPin\n#define BEAM_TEST_B secondBeamPin\n#include \"'+str(ROOT/'tests/beam_native.h')+'\"\n')
            (p/'test.cpp').write_text(source+'\n#include "'+str(ROOT/'src/services/ArchEffects.cpp')+'"\n'+harness)
            subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(p),'-I'+str(ROOT/'tests/arch_stubs'),'-I'+str(ROOT/'include'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
            subprocess.run([str(p/'test')],check=True)
