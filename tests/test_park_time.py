"""Compile the shared worker with fake UDP, NVS and independent clocks."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
STUBS=r'''
#include <cassert>
#include <string>
#include <cstring>
#include <ctime>
#include <sys/time.h>
#include "traffic/ParkTime.h"
#include "traffic/PassagePolicy.h"
using String=std::string;
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ++*p
#define portEXIT_CRITICAL(p) --*p
#define WL_CONNECTED 1
#define pdPASS 1
int xTaskCreate(void(*)(void*),const char*,int,void*,int,void*){return 1;}
long long elapsed=0, systemClock=1797552000000LL;
long long esp_timer_get_time(){return elapsed*1000;}
int readTime(timeval* t,void*){t->tv_sec=systemClock/1000;t->tv_usec=systemClock%1000*1000;return 0;}
int writeTime(timeval* t,void*){systemClock=t->tv_sec*1000LL+t->tv_usec/1000;return 0;}
#define gettimeofday readTime
#define settimeofday writeTime
bool rtcReady=true;
struct DateTime{
 bool isValid(){return true;}
 int year(){return 2026;} int month(){return 12;} int day(){return 17;}
 int hour(){return 23;} int minute(){return 59;} int second(){return 59;}
};
// Deliberately offers no RTC adjust method.
struct Clock{DateTime now(){return {};}bool lostPower(){return false;}}rtc;
struct Preferences{
 bool begin(const char*,bool){return true;}
 size_t getBytesLength(const char*){return 0;}
 size_t getBytes(const char*,void*,size_t){return 0;}
 size_t putBytes(const char*,void*,size_t n){return n;}
};
struct IPAddress{bool fromString(const char* h){return !strcmp(h,"192.168.3.1");}
 bool operator==(IPAddress){return true;}};
bool wifi=true,primary=false,backup=true;
struct Net{int status(){return wifi;}bool hostByName(const char*,IPAddress&){return backup;}}WiFi;
void esp_fill_random(void* b,size_t n){memset(b,4,n);}
unsigned esp_random(){return 48;}
unsigned queries=0;
uint32_t seconds=1797573601U;
struct WiFiUDP{
 bool begin(int){return true;}
 bool beginPacket(IPAddress,int){return true;}
 size_t write(uint8_t*,size_t n){return n;}
 bool endPacket(){return ++queries!=1 || primary;}
 int parsePacket(){return 48;}
 IPAddress remoteIP(){return {};} int remotePort(){return 123;}
 int read(uint8_t*b,size_t){
   b[0]=0x24;b[1]=2;memset(b+24,4,8);
   uint32_t stamp=seconds+2208988800U;
   for(int i=0;i<4;i++)b[40+i]=stamp>>(24-8*i);
   return 48;
 }
};
void delay(int);
'''
CHECK=r'''
traffic::PassagePolicy vehicle;
int step=0;
void delay(int ms){
 using namespace parkTime;
 elapsed+=ms;
 if(ms!=200)return;
 auto s=snapshot();
 assert(!guard);
 switch(++step){
 case 1:
   assert(s.online && !strcmp(s.lastServer,"time.cloudflare.com"));
   assert(s.correction>0);
   vehicle.update(false,false,0,100,950);
   vehicle.update(true,false,100,100,950);
   requested={"new.lan","time.cloudflare.com"};state.pending=true;
   seconds-=86400;primary=true;break;
 case 2:
   assert(s.online && s.correction<0 && !strcmp(s.lastServer,"new.lan"));
   assert(rtc.now().day()==17);
   vehicle.update(true,true,500,100,950);
   wifi=false;break;
 case 3:
   assert(!s.online && s.fallback && s.success && s.saved);
   vehicle.update(false,false,1600,100,950);
   assert(vehicle.finished && vehicle.accepted && vehicle.start==100);
   wifi=true;break;
 case 4:
   assert(s.online && !strcmp(s.lastServer,"new.lan"));
   vehicle.update(false,false,1800,100,950);
   assert(!vehicle.finished);throw 1;
 default:assert(false);
 }
}
int main(){
 using namespace parkTime;
 assert(validPair(defaults));
 for(auto bad:{"","a b","1.2.3.999","a..b","-host","name-","http://bad","a:123"})
    assert(!validHost(bad));
 uint8_t packet[48]={},token[8]={};
 packet[0]=0x24;packet[1]=2;packet[40]=240;
 assert(replyMs(packet,48,token,100)>0);
 packet[24]=1;assert(!replyMs(packet,48,token,100));
 packet[24]=0;packet[1]=0;assert(!replyMs(packet,48,token,100));
 packet[1]=1;assert(!replyMs(packet,47,token,100));
 assert(!replyMs(packet,48,token,1600));
 parkTime::begin();
 assert(localStamp(systemClock)=="2026-12-17 23:59:59");
 try{worker(nullptr);}catch(int){assert(step==4);}
}
'''
class TimeTest(unittest.TestCase):
 def test_failover_and_live_change(self):
  with tempfile.TemporaryDirectory() as folder:
   tmp=Path(folder)
   source=(ROOT/'src/services/ParkTime.cpp').read_text().split('bool formatTimeStatus(')[0]
   source='\n'.join(x for x in source.splitlines() if not x.startswith('#include'))
   unit=STUBS+'\n#include "traffic/RecordingPolicy.h"\n'+source+'\n}\n'+CHECK
   subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-I'+str(ROOT/'include'),'-x','c++','-','-o',str(tmp/'worker')],input=unit,text=True,check=True)
   subprocess.run([tmp/'worker'],timeout=4,check=True)

 def test_time_contract_and_maximum_packet(self):
  import json,re
  source=(ROOT/'src/services/ParkTime.cpp').read_text()
  fields=dict(primary='x'*95,backup='x'*95,active='x'*95,lastServer='x'*95,
    lastSync='2026-12-18 10:59:35',correctionMs=-(2**63),rtc='x'*19,
    rtcAgeSec=2**64-1,system='x'*19,source='Unavailable',health='Time worker unavailable',
    pending=False,saved=False,rtcHealth='x'*22,rtcOffsetMs=-(2**63),rtcUncertaintyMs=200,rtcLastSync='x'*19,rtcCorrectionMs=-(2**63))
  self.assertEqual(set(re.findall(r'd\["(\w+)"\]',source)),set(fields))
  self.assertIn('formatTimeStatus(json,sizeof(json))',source)
  length=len(json.dumps(fields,separators=(',',':')))
  capacity=int(re.search(r'counterStatusCapacity = (\d+)',(ROOT/'include/traffic/CounterStatus.h').read_text())[1])
  self.assertLess(length,capacity)
  for device in ['CarCounter','GateCounter']:
   self.assertLessEqual(5+2+len('msb/traffic/'+device+'/System/timeStatus')+length,1024)
 def test_actual_recording_clock(self):
  # Run the production loop reader against a ticking local-civil DS3231.
  source=(ROOT/'src/services/ParkTime.cpp').read_text()
  code=source[source.index('DateTime recordingClockNow()'):source.index('void routes()')]
  stubs=STUBS[:STUBS.index('struct DateTime')] + r"""
int64_t base=0,shift=0;
unsigned writes=0;
bool lost=false,quiet=true,idle=true,window=true,fail=false;
struct DateTime {
 time_t raw;
 tm fields{};
 DateTime(time_t v):raw(v){gmtime_r(&raw,&fields);}
 DateTime(int y,int m,int d,int h,int n,int s){
 fields.tm_year=y-1900;fields.tm_mon=m-1;fields.tm_mday=d;
 fields.tm_hour=h;fields.tm_min=n;fields.tm_sec=s;raw=timegm(&fields);}
 int year(){return fields.tm_year+1900;} int hour(){return fields.tm_hour;}
 int minute(){return fields.tm_min;} int second(){return fields.tm_sec;}
 uint32_t unixtime(){return raw;} bool isValid(){return true;}
};
struct Clock {
 DateTime now(){return DateTime((base+elapsed+shift)/1000);}
 bool lostPower(){return lost;}
 void adjust(DateTime d){++writes;if(!fail)shift=int64_t(d.unixtime())*1000-base-elapsed;}
}rtc;
bool clockMaintenanceMinute(int){return window;}
bool journalAllowsClockStep(uint32_t){return idle;}
bool officialShowNow(){return false;}bool countsReady(){return true;}
bool recordingBeamsQuiet(){return quiet;}bool recordingDecisionsIdle(){return quiet;}int recordingYear(){return 2026;}
namespace parkTime {
void sampleRtc(){}
"""
  check=r"""
}
int main(int argc,char**argv){
 using namespace parkTime;
 assert(argc==2);String mode=argv[1];
 setenv("TZ","CST6CDT,M3.2.0,M11.1.0",1);tzset();
 base=1000LL*DateTime(2026,12,18,mode=="show"?17:13,24,15).unixtime();
 state.success=base+21600000;state.online=true;state.rtt=20;
 shift=mode=="ahead"?2100:-1700;
 if(mode=="offline")state.online=false;
 if(mode=="busy")quiet=false;
 if(mode=="slow")state.rtt=450;
 if(mode=="loss")lost=true;
 if(mode=="changed")state.pending=true;
 if(mode=="date")shift=86400000;
 if(mode=="guard")idle=false;
 if(mode=="reset")window=false;
 if(mode=="aligned")shift=75;
 if(mode=="failed")fail=true;
 if(mode=="boundary"){base+=43000;state.success+=43000;shift=4000;}
 for(elapsed=0;elapsed<(mode=="boundary"?1800:12000);elapsed+=25)recordingClockNow();
 if(mode=="ahead"||mode=="behind"){
   assert(writes==1 && !strcmp(state.recording,"Aligned") && llabs(state.offset)<100);
   assert(state.adjusted && ((state.rtcCorrection>0)==(mode=="behind")));
 }else if(mode=="failed"){assert(writes==1 && strcmp(state.recording,"Aligned"));}
 else assert(!writes);
}
"""
  unit=stubs+source[source.index('portMUX_TYPE guard'):source.index('String localStamp')]+code+check
  with tempfile.TemporaryDirectory() as tmp:
   subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-I'+str(ROOT/'include'),'-x','c++','-','-o',tmp+'/clock'],input=unit,text=True,check=True)
   for case in ('ahead','behind','aligned','busy','show','changed','slow','date','offline','loss','guard','reset','failed','boundary'):
    subprocess.run([tmp+'/clock',case],check=True)
