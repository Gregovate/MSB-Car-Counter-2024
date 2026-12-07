from pathlib import Path
import json,subprocess,tempfile,unittest,shutil
ROOT=Path(__file__).resolve().parents[1]
class FileManager(unittest.TestCase):
 def test_actual_routes_work_without_sd_and_default_to_active_season(self):
  header=r'''#pragma once
#include <string>
#include "traffic/MqttReportingStatus.h"
MqttReportingStatus mqttReportingStatus(){return {"RETRY_WAIT",1,9,8,2};}
#include <vector>
#include <map>
#include <functional>
#include <cassert>
#include <cstdio>
#include <ctime>
#include <cstdint>
#define MQTT_PUB_ENTER_CARS "enter"
#define PROGMEM
#define HTTP_GET 0
struct String:std::string {using std::string::string;String()=default;String(const std::string&s):std::string(s){}String(size_t v):std::string(std::to_string(v)){} };
struct AsyncWebServerResponse {int status;std::string type,body;void addHeader(const char*,const char*){} };
struct AsyncWebServerRequest {
 AsyncWebServerResponse result{};
 AsyncWebServerResponse* legacyBeginResponse(int n,const char*t,const char*b){result={n,t,b};return &result;}
 AsyncWebServerResponse* beginResponse(int n,const char*t,const char*b){return legacyBeginResponse(n,t,b);}
 void send(AsyncWebServerResponse*){}
 void send(int n,const char*t,const String&b){result={n,t,b};}
};
struct Server{std::map<std::string,std::function<void(AsyncWebServerRequest*)>> routes;
 template<class F>void on(const char*p,int,F f){routes[p]=f;}}server;
String currentDirectory="/";
#ifdef TEST_STRING_SEASON
String seasonFolder="/GC/2026";
#else
char seasonFolder[32]="/GC/2026";
#endif
const char* THIS_MQTT_CLIENT="espGateCounter";const char* FWVersion="test";
String bootTimestamp="2026-12-06 08:04:51";
unsigned long millis(){return 119000UL;}
const char* sdReason="PREBOOT_PASSAGE_UNCONFIRMED";
const char* storageCardHealth(const char* fallback){return sdReason[0]?sdReason:fallback;}
bool sdAvailable=false,ready=true;int totalDailyCars=19,totalShowCars=21;
bool countsReady(){return ready;}const char* trafficJournalHealth(){return "OK";}
const char* trafficJournalArchiveHealth(){return sdAvailable?"OK":"SD_OFFLINE_FLASH_ONLY";}
const char* carDec4BootStatus(){return "COMPLETED";}
uint32_t trafficJournalFreeRecords(){return 3249;}const char* beamCaptureHealth(){return "OK";}
uint32_t passageDebugSaveFailures(){return 0;}
uint32_t beamCaptureDropped(){return 0;}
struct File{int kind=0,cursor=0;operator bool()const{return kind!=0;}bool isDirectory(){return kind==1||kind==2;}
 File openNextFile(){++cursor;return {cursor==1?2:cursor==2?3:0,0};}
 const char* name(){return kind==2?"TrafficJournal":"EnterLog.csv";}
 size_t size(){return 99;}time_t getLastWrite(){return 0;}void close(){} };
File recordingOpen(const String&){return {1,0};}
void listSDFiles(AsyncWebServerRequest*);
'''
  harness=r'''
int main(){setupFileManagerRoutes();AsyncWebServerRequest req;
 server.routes.at("/counter-theme.css")(&req);assert(req.result.type=="text/css" && req.result.body==":root{--accent:#164aa0}");
 THIS_MQTT_CLIENT="espCarCounter";server.routes.at("/counter-theme.css")(&req);
 assert(req.result.body==":root{--accent:#ae1e1e}");THIS_MQTT_CLIENT="espGateCounter";
 server.routes.at("/")(&req);assert(currentDirectory=="/GC/2026" && req.result.status==200);
 assert(req.result.body.find("Storage and recovery")!=std::string::npos);
 server.routes.at("/showSummary.html")(&req);assert(req.result.body.find("Copy report for email")!=std::string::npos);
 server.routes.at("/showSummaryBuckets.html")(&req);assert(req.result.body.find("Print / Save PDF")!=std::string::npos);
 server.routes.at("/storageStatus")(&req);assert(req.result.status==200);
 assert(req.result.body.find("\"sdAvailable\":false")!=std::string::npos);
 assert(req.result.body.find("\"journalFreeRecords\":3249")!=std::string::npos);
 assert(req.result.body.find("\"dec4Cleanup\":\"COMPLETED\"")!=std::string::npos);
 assert(req.result.body.find("\"mqttState\":\"RETRY_WAIT\",\"mqttBrokerSlot\":1,\"mqttConnectAttempts\":9,\"mqttFailedAttempts\":8,\"mqttEchoTimeouts\":2")!=std::string::npos);
 assert(totalDailyCars==19 && totalShowCars==21);
 char mqtt[counterStatusCapacity];
 assert(formatCounterStatus(mqtt,sizeof(mqtt),true) && req.result.body.find(std::string(mqtt).substr(0,std::string(mqtt).size()-1))==0);
 assert(req.result.body.find("\"sdRecoveryReason\":\"PREBOOT_PASSAGE_UNCONFIRMED\"")!=std::string::npos);
 std::puts(mqtt);
 char tiny[10];assert(!formatCounterStatus(tiny,sizeof(tiny),true));
 assert(std::string(mqtt).size()+5+2+sizeof("msb/traffic/GateCounter/System/status")<768);
 server.routes.at("/listFiles")(&req);assert(req.result.status==503);
 sdAvailable=true;server.routes.at("/listFiles")(&req);
 assert(req.result.status==200 && req.result.body.find("TrafficJournal/")!=std::string::npos);
 assert(req.result.body.find("EnterLog.csv")!=std::string::npos);
 currentDirectory="/";server.routes.at("/")(&req);assert(currentDirectory==seasonFolder);
 ready=false;server.routes.at("/storageStatus")(&req);
 assert(req.result.body.find("\"countsReady\":false")!=std::string::npos);
 assert(formatCounterStatus(mqtt,sizeof(mqtt),true));
 assert(std::string(mqtt).find("\"daily\":null,\"show\":null")!=std::string::npos);
 assert(req.result.body.find("\"daily\":19,\"show\":21")!=std::string::npos);
}
'''
  with tempfile.TemporaryDirectory() as tmp:
   p=Path(tmp);(p/'traffic').mkdir();(p/'traffic/Firmware.h').write_text(header)
   (p/'test.cpp').write_text('#include "'+str(ROOT/'src/services/CounterStatus.cpp')+'"\n#include "'+str(ROOT/'src/services/FileManagerService.cpp')+'"\n'+harness)
   subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(p),'-I'+str(ROOT/'include'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
   snapshot=json.loads(subprocess.check_output([str(p/'test')],text=True))
   self.assertEqual(list(snapshot), ['device','firmware','boot','uptimeMs','seasonFolder','countsReady','daily','show',
                                     'mqttState','mqttBrokerSlot','mqttConnectAttempts','mqttFailedAttempts','mqttEchoTimeouts',
                                     'sdAvailable','sdRecoveryReason','journalHealth','journalArchive','journalFreeRecords',
                                     'beamCaptureHealth','beamCaptureDropped'])
   self.assertEqual(snapshot['sdRecoveryReason'],'PREBOOT_PASSAGE_UNCONFIRMED')
   subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-DTEST_STRING_SEASON','-I'+str(p),'-I'+str(ROOT/'include'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
   subprocess.run([str(p/'test')],check=True)
 def test_embedded_page_matches_shared_html_and_script_runs(self):
  html=(ROOT/'data/index.html').read_text();header=(ROOT/'include/traffic/FileManagerPage.h').read_text()
  self.assertEqual(header.split('R"CCPAGE(',1)[1].rsplit(')CCPAGE";',1)[0],html)
  script=html.split('<script>',1)[1].split('</script>',1)[0]
  if not shutil.which('node'):self.skipTest('Node required for UI execution check')
  harness=r'''
const assert=require('assert');const elements={};
function element(){return {textContent:'',hidden:false,value:'',appendChild(child){this.valueNode=child;if(this.children)this.children.push(child);},replaceChildren(...v){this.children=v;},style:{setProperty(){}}};}
global.document={documentElement:element(),getElementById(id){return elements[id]||(elements[id]=element());},createElement:element};
global.setInterval=()=>0;
let device='espGateCounter',reason='';
let archiveState='SD_OFFLINE_FLASH_ONLY';
global.fetch=async(url)=>({ok:true,text:async()=>url==='/storageStatus'?JSON.stringify({device,sdRecoveryReason:reason,passageDebugSaveFailures:0,firmware:'test',seasonFolder:'/GC/2026',sdAvailable:false,countsReady:true,journalHealth:'OK',journalArchive:archiveState,journalFreeRecords:1200,beamCaptureHealth:'OK',beamCaptureDropped:0,passageDebugSaveFailures:0,daily:3,show:21}):'SD OFFLINE'});
'''
  checks=r'''
setImmediate(async()=>{assert.equal(document.title,'Gate Counter File Manager');assert.equal(elements.title.textContent,document.title);assert.equal(elements.health.children.at(-1).textContent,'Season exits');assert.equal(elements.directory.value,'/GC/2026');assert.equal(elements.health.children.length,9);assert.equal(elements.files.textContent,'SD OFFLINE');assert(elements.health.children[0].className.includes('bad'));
 for (const [state, expectedClass, expectedText] of [
   ['IDLE', 'metric good', 'Idle'],
   ['SD_RECOVERY_REQUIRED', 'metric bad', 'Inspect SD — records held'],
   ['DEFERRED_UNTIL_MIDNIGHT', 'metric', 'Scheduled for midnight'],
   ['NOT_ATTEMPTED', 'metric', 'Awaiting first check'],
   ['ARCHIVING_BEFORE_SHOW', 'metric', 'Archiving before show'],
   ['VERIFYING_ARCHIVE', 'metric', 'Verifying archive'],
   ['OK', 'metric good', 'OK'],
   ['FLASH_NOT_READY', 'metric bad', 'FLASH_NOT_READY'],
   ['SD_WRITE_VERIFY_FAILED_RETRY', 'metric bad', 'SD_WRITE_VERIFY_FAILED_RETRY'],
   ['SD_OFFLINE_FLASH_ONLY', 'metric bad', 'SD_OFFLINE_FLASH_ONLY'],
 ]) {
   archiveState = state;
   await status();
   const tile = elements.health.children.find(item => item.textContent === 'Journal maintenance');
   assert.equal(tile.className, expectedClass, state);
   assert.equal(tile.valueNode.textContent, expectedText, state);
 }
 archiveState='SD_RECOVERY_REQUIRED';reason='PREBOOT_PASSAGE_UNCONFIRMED';await status();
 assert.match(elements.health.children[3].valueNode.textContent,/Pre-reboot passage unverified/);
 const gateLabels=elements.health.children.map(i=>i.textContent);
 device='espCarCounter';await status();
 assert.equal(document.title,'Car Counter File Manager');assert.equal(elements.title.textContent,document.title);
 const carLabels=elements.health.children.map(i=>i.textContent);
 assert.deepEqual(carLabels.slice(0,7),gateLabels.slice(0,7));
 assert.deepEqual(carLabels.slice(7),['Daily entries','Show total','Passage debug save failures since boot']);
});
'''
  with tempfile.TemporaryDirectory() as tmp:
   p=Path(tmp)/'page.js';p.write_text(harness+script+checks)
   subprocess.run(['node',str(p)],check=True)
