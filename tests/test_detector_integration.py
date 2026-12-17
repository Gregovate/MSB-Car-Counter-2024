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
#include "traffic/LivePassage.h"
// Check that no response writes happen with the trace lock held.
#include <Ticker.h>
#define portENTER_CRITICAL(lock) do { assert(!*(lock));++*(lock); } while(0)
#define portEXIT_CRITICAL(lock) do { assert(*(lock)==1);--*(lock); } while(0)
struct Print {
 std::string csv;
 bool full=false;
 size_t write(const uint8_t* p,size_t n);
};
bool livePassagesEnabled(){return false;}
void startLivePassages(const traffic::CarDetector&,const traffic::CarPins&){}
bool livePassageStartFailed(){return true;}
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
size_t Print::write(const uint8_t* p,size_t n) {
 assert(!traceMux);
 if(full && !csv.empty())return 0;
 csv.append(reinterpret_cast<const char*>(p),n);
 return n;
}
// Force a failed task allocation. Exercise the fallback loop and actual
// passage accounting callbacks, lamp writes, alarm, and debug persistence.
void run(int a,int b,unsigned ms){
 pins[firstBeamPin]=a;pins[secondBeamPin]=b;
 for(unsigned i=0;i<ms;++i,++ticks)detectCar();
}
void forward(){run(1,0,200);run(1,1,800);run(0,1,300);run(0,0,120);}
void walk(){run(1,0,200);run(1,1,200);run(0,1,99);run(0,0,200);}
unsigned events(){unsigned n=0;for(auto&m:messages)if(m.topic=="msb/traffic/CarCounter/Sensors/passageEvent" && m.payload.size() && m.payload.find("SESSION")==std::string::npos) {++n;assert(!m.retained);}return n;}
int main(){
 run(0,0,300);run(0,1,600);run(0,0,100);
 assert(totalDailyCars==26 && events()==0 && noCarTimer==0 && writes==0);
 assert(!handlePassageDebugCommand("other","ON"));
 const char* command="msb/traffic/CarCounter/Config/passageDebug";
 assert(handlePassageDebugCommand(command,"ON"));assert(passageDebug);
 walk();assert(totalDailyCars==26 && events()==1);
 auto last=messages.back().payload;
 assert(last.find("B_CLEAR_BEFORE_A_DELAY")!=std::string::npos);
 assert(last.find("\"before\":26,\"after\":26")!=std::string::npos);
 forward();assert(totalDailyCars==27 && noCarTimer>0 && pins[greenArchPin]);
 run(0,0,4580);forward();assert(totalDailyCars==28 && timeBetweenCars_ms==6000);
 run(1,0,200);run(1,1,1000);assert(passage.qualified && pins[redArchPin]);
 run(1,0,400);assert(totalDailyCars==29 && pins[greenArchPin]);
 run(0,0,200);assert(totalDailyCars==29);
 // Waiting with only B high and a stopped vehicle must both raise alarms.
 run(0,1,60100);assert(carStuckAlarmActive);run(0,0,200);assert(!carStuckAlarmActive);
 run(1,0,200);run(1,1,60100);assert(carStuckAlarmActive && totalDailyCars==29);
 run(0,1,1500);serviceIdleArchPattern();
 assert(pins[redArchPin] && carStuckAlarmActive);
 run(0,0,200);assert(!carStuckAlarmActive && totalDailyCars==30);
 unsigned before=events();handlePassageDebugCommand(command,"OFF");
 forward();assert(totalDailyCars==31 && events()==before);
 handlePassageDebugCommand(command,"ON");resetPassageDebugConnection();assert(passageDebug);
 assert(messages.back().payload=="ON");
 assert(lastPath=="/CC/2026/PassageDebug-2026-11-28.jsonl");
 assert(disk.find("2026-11-28 20:23:42")!=std::string::npos);
 size_t old=disk.size();
 online=false;walk();forward();
 assert(disk.substr(old).find("REJECT")!=std::string::npos);
 assert(disk.substr(old).find("ACCEPT")!=std::string::npos);
 sdAvailable=false;walk();assert(passageDebugSaveFailures()==1);
 sdAvailable=true;corruptRead=true;walk();assert(passageDebugSaveFailures()==2);
 corruptRead=false;walk();assert(passageDebugSaveFailures()==2);
 online=true;
 // November 27 recorded intervals. An early B interruption does not
 // change the first A-to-B measurement or add another count.
 int baseline=totalDailyCars;
 run(1,0,345);run(1,1,54);run(1,0,212);run(1,1,1833);run(0,1,403);run(0,0,250);
 assert(totalDailyCars==baseline+1 && abFollow_ms==345 && timeToPassMS==2848);
 assert(messages.back().payload.find("ACCEPTED_FORWARD")!=std::string::npos);
 waitDuration=950;
 // X has already cleared A. Y blocks A a second time before X clears B.
 run(1,0,600);run(1,1,400);assert(!passage.qualified);
 run(1,1,1);assert(passage.qualified && pins[redArchPin]);
 run(0,1,1200);run(1,1,1800);
 assert(totalDailyCars==baseline+1 && pins[redArchPin]);
 run(1,0,400);assert(totalDailyCars==baseline+2 && pins[greenArchPin]);
 run(1,1,800);assert(pins[redArchPin]);run(0,1,900);run(0,0,200);
 assert(totalDailyCars==baseline+3 && pins[greenArchPin] && clearBeforePassage==0);
 // A stopped vehicle should not be discarded after the alarm.
 run(1,0,1500);run(1,1,1000);run(0,1,60000);
 assert(carStuckAlarmActive && pins[redArchPin]);run(0,0,200);
 assert(totalDailyCars==baseline+4 && !carStuckAlarmActive);
 // Qualified first interruption followed by a 52 ms B clear/rebreak.
 // The fallback, live task and debug file must all agree on one count.
 run(1,0,576);run(1,1,379);run(0,1,62);run(1,1,153);run(1,0,52);
 run(1,1,1878);run(0,1,465);run(0,0,435);
 assert(totalDailyCars==baseline+5 && pins[greenArchPin]);
 assert(disk.find("B_REBREAK_TOO_SOON")!=std::string::npos);
 assert(disk.find(R"("followMs":205,"bGapMs":52)")!=std::string::npos);
 assert(disk.find(R"("startUpMs":)")!=std::string::npos);
 assert(disk.find(R"("endUpMs":)")!=std::string::npos);
 run(1,0,200);run(1,1,64);run(0,1,2100);run(0,0,200);
 assert(totalDailyCars==baseline+5 && disk.find("A_CLEAR_BEFORE_DELAY")!=std::string::npos);
 // Reproduce the interrupted 90 approach. An intervening A flicker
 // never survives the 50 ms input filter. The diary uses original
 // approach timing but measures the full hold from the new rise.
 run(1,0,333);run(0,0,67);run(1,0,33);run(0,0,100);
 run(0,1,1000);run(1,1,999);assert(!pins[redArchPin]);
 run(1,1,2);assert(pins[redArchPin]);
 run(1,1,32);run(0,1,1667);run(0,0,200);
 assert(totalDailyCars==baseline+6 && abFollow_ms==533 && timeToPassMS==4234);
 assert(passage.aMs==1033 && passage.bMs==3700 && clearBeforePassage>0);
 assert(disk.find(R"("order":"A_GAP_THEN_B")")!=std::string::npos);
 // Trace still captures an ignored start and recovery with no SD or
 // debug. New ordinary counts do not evict every older exception.
 handlePassageDebugCommand(command,"OFF");sdAvailable=false;
 size_t priorDisk=disk.size();
 run(0,1,600);run(1,1,1100);run(1,0,300);run(0,0,400);
 assert(totalDailyCars==baseline+6);
 for(int i=0;i<24;++i)forward();
 assert(totalDailyCars==baseline+30 && disk.size()==priorDisk);
 Print out;
 assert(writePassageTrace(out));
 assert(out.csv.find("NO_FORWARD_START")!=std::string::npos);
 assert(out.csv.find("A_GAP_THEN_B")!=std::string::npos);
 assert(out.csv.find("ACCEPTED_FORWARD")!=std::string::npos);
 assert(out.csv.find("QUALIFIED")!=std::string::npos);
 size_t pos=out.csv.find('\n')+1;
 unsigned rows=0,previous=0;
 while(pos<out.csv.size()){
   unsigned seq=std::stoul(out.csv.substr(pos));
   assert(seq>previous);
   previous=seq;++rows;
   pos=out.csv.find('\n',pos)+1;
 }
 assert(rows>96 && rows<=128 && previous==traceSeq);
 Print full;full.full=true;
 assert(!writePassageTrace(full));
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp);(p/'traffic').mkdir();(p/'traffic/Firmware.h').write_text(header+'\n#define BEAM_TEST_A firstBeamPin\n#define BEAM_TEST_B secondBeamPin\n#include \"'+str(ROOT/'tests/beam_native.h')+'\"\n')
            (p/'test.cpp').write_text(source+'\n#include "'+str(ROOT/'src/services/ArchEffects.cpp')+'"\n'+harness)
            subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(p),'-I'+str(ROOT/'tests/arch_stubs'),'-I'+str(ROOT/'include'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
            subprocess.run([str(p/'test')],check=True)
