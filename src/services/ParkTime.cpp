#include "traffic/Firmware.h"
#include "traffic/ParkTime.h"
#include "traffic/CounterStatus.h"
#include "traffic/RecordingPolicy.h"
#include <Preferences.h>
#include <WiFiUdp.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <sys/time.h>

namespace parkTime {
namespace {
portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
struct State {
    Servers servers=defaults;
    bool pending=false, running=false, saved=true, online=false, fallback=false;
    int64_t rtcMs=0, sampled=0, success=0, correction=0;
    int64_t anchor=0,reference=0,observed=0,offset=0,adjusted=0,rtcCorrection=0;
    unsigned rtt=0;
    int error=0;
    const char* recording="Measuring";
    bool measured=false;
    char lastServer[96]={};
    const char* health="Starting";
};
State state;
Servers requested;
int64_t monotonic(){return esp_timer_get_time()/1000;}
int64_t systemMs(){
    timeval t{};
    gettimeofday(&t,nullptr);
    return int64_t(t.tv_sec)*1000+t.tv_usec/1000;
}
bool setSystem(int64_t ms){
    timeval t{};
    t.tv_sec=ms/1000;
    t.tv_usec=(ms%1000)*1000;
    return settimeofday(&t,nullptr)==0;
}
State snapshot(){
    portENTER_CRITICAL(&guard);
    State copy=state;
    portEXIT_CRITICAL(&guard);
    return copy;
}
int64_t rtcEstimate(const State& s){
    return s.rtcMs ? s.rtcMs+monotonic()-s.sampled : 0;
}
String localStamp(int64_t ms){
    if(!ms)return "Unavailable";
    time_t epoch=ms/1000;
    struct tm local{};
    char buf[32]={};
    if(!localtime_r(&epoch,&local))return "Unavailable";
    strftime(buf,sizeof(buf),"%Y-%m-%d %H:%M:%S",&local);
    return String(buf);
}
bool validPair(const Servers& s){
    return !s.primary[95] && !s.backup[95] && validHost(s.primary) &&
           validHost(s.backup) && strcasecmp(s.primary,s.backup)!=0;
}

// Only the background task touches DNS, sockets and persistent settings.
// The HTTP handler just queues a validated pair. Never block the beam loop.
int64_t query(const char* host,unsigned& rtt){
    IPAddress ip;
    if(!ip.fromString(host) && !WiFi.hostByName(host,ip))return 0;
    WiFiUDP udp;
    uint8_t packet[48]={},token[8];
    esp_fill_random(token,sizeof(token));
    packet[0]=0x23;
    memcpy(packet+40,token,8);
    if(!udp.begin(49152+(esp_random()%16384)) || !udp.beginPacket(ip,123))return 0;
    int64_t start=monotonic();
    if(udp.write(packet,sizeof(packet))!=sizeof(packet) || !udp.endPacket())return 0;
    while(monotonic()-start<1500){
        if(udp.parsePacket()>0){
            if(!(udp.remoteIP()==ip) || udp.remotePort()!=123)return 0;
            int n=udp.read(packet,sizeof(packet));
            rtt=unsigned(monotonic()-start);
            return replyMs(packet,n,token,rtt);
        }
        delay(10);
    }
    return 0;
}

void worker(void*){
    Preferences prefs;
    bool storage=prefs.begin("park-time",false);
    Servers config=defaults, loaded{};
    const size_t bytes=storage ? prefs.getBytesLength("pair") : 0;
    if(bytes==sizeof(loaded) &&
       prefs.getBytes("pair",&loaded,sizeof(loaded))==sizeof(loaded) && validPair(loaded))
        config=loaded;
    else if(bytes)loaded.primary[0]=0;
    portENTER_CRITICAL(&guard);
    state.servers=config;
    state.saved=storage && (!bytes || validPair(loaded));
    state.running=true;
    portEXIT_CRITICAL(&guard);
    int64_t due=0;
    bool connected=false;
    for(;;){
        if(snapshot().pending){
            portENTER_CRITICAL(&guard);
            config=requested;
            portEXIT_CRITICAL(&guard);
            bool saved=storage && prefs.putBytes("pair",&config,sizeof(config))==sizeof(config);
            portENTER_CRITICAL(&guard);
            state.servers=config;
            state.pending=false;
            state.saved=saved;
            state.online=false;
            state.health="Checking new servers";
            portEXIT_CRITICAL(&guard);
            due=0;
        }
        bool wifi=WiFi.status()==WL_CONNECTED;
        if(wifi!=connected){connected=wifi;due=0;}
        if(monotonic()>=due){
            unsigned rtt=0;
            int64_t target=wifi ? query(config.primary,rtt) : 0;
            bool backup=!target;
            if(wifi && backup && !snapshot().pending)target=query(config.backup,rtt);
            const int64_t anchor=monotonic();
            State before=snapshot();
            if(before.pending)continue;
            int64_t old=systemMs();
            bool known=old>=1767225600000LL;
            bool ok=target && setSystem(target);
            // Publish a monotonic reference. Only the foreground may discipline the RTC.
            bool fallback=false;
            if(!ok && before.rtcMs && monotonic()-before.sampled<15000)
                fallback=setSystem(rtcEstimate(before));
            portENTER_CRITICAL(&guard);
            state.online=ok;
            state.fallback=fallback;
            if(ok){
                state.success=target;state.anchor=anchor;state.rtt=rtt;
                state.measured=known;
                state.correction=target-old;
                strcpy(state.lastServer,backup?config.backup:config.primary);
            }
            state.health=ok ? (backup?"Backup active":"Synchronized") :
                !fallback?"No valid source":!wifi?"Wi-Fi offline":"NTP unavailable";
            portEXIT_CRITICAL(&guard);
            // Retry primary promptly on backup and immediately on reconnect.
            due=monotonic()+(ok ? (backup?300000:900000) : 60000);
        }
        delay(200);
    }
}
}

// I2C stays on the existing foreground owner. Convert DS3231 local civil
// time to UTC once per sample. No time request ever reads I2C directly.
void sampleRtc(){
    int64_t ms=0;
    if(rtcReady && !rtc.lostPower()){
        DateTime t=rtc.now();
        if(t.isValid() && traffic::validYear(t.year())){
            struct tm civil{};
            civil.tm_year=t.year()-1900; civil.tm_mon=t.month()-1; civil.tm_mday=t.day();
            civil.tm_hour=t.hour(); civil.tm_min=t.minute(); civil.tm_sec=t.second();
            civil.tm_isdst=-1;
            time_t epoch=mktime(&civil);
            if(epoch>0)ms=int64_t(epoch)*1000;
        }
    }
    int64_t at=monotonic();
    portENTER_CRITICAL(&guard);
    state.rtcMs=ms;
    state.sampled=at;
    portEXIT_CRITICAL(&guard);
}

void begin(){
    setenv("TZ","CST6CDT,M3.2.0,M11.1.0",1);
    tzset();
    sampleRtc();
    if(state.rtcMs)state.fallback=setSystem(state.rtcMs);
    if(xTaskCreate(worker,"park-time",6144,nullptr,1,nullptr)!=pdPASS)
        state.health="Time worker unavailable";
}

// Both transports use one RAM snapshot. Publishing never requests an NTP
// exchange, reads the RTC bus, adjusts time or writes settings.
bool formatTimeStatus(char* out, size_t capacity){
    const State s=snapshot();
    JsonDocument d;
    d["primary"]=s.servers.primary;
    d["backup"]=s.servers.backup;
    d["active"]=s.online?s.lastServer:"None";
    d["lastServer"]=s.lastServer;
    d["lastSync"]=s.success?localStamp(s.success):String("None since boot");
    if(s.measured)d["correctionMs"]=s.correction;
    else d["correctionMs"]=nullptr;
    d["rtc"]=localStamp(s.rtcMs);
    d["rtcAgeSec"]=(monotonic()-s.sampled)/1000;
    const int64_t now=systemMs();
    d["system"]=localStamp(now>=1767225600000LL?now:0);
    d["source"]=s.online?"NTP":(s.rtcMs && s.fallback)?"RTC":"Unavailable";
    d["health"]=s.health;
    const int64_t age=monotonic()-s.observed;
    const bool fresh=s.online && !s.pending && s.rtt<=200 && s.observed &&
        s.reference==s.anchor && age<=15000 && s.rtcMs && monotonic()-s.anchor<=960000;
    d["rtcHealth"]=!s.rtcMs?"RTC invalid":!s.online?"RTC offline source":
        s.pending?"Changing servers":s.rtt>200?"NTP delay high":
        fresh?s.recording:!s.observed?s.recording:"Measuring";
    if(fresh){d["rtcOffsetMs"]=s.offset;d["rtcUncertaintyMs"]=s.error;}
    else {d["rtcOffsetMs"]=nullptr;d["rtcUncertaintyMs"]=nullptr;}
    d["rtcLastSync"]=localStamp(s.adjusted);
    if(s.adjusted)d["rtcCorrectionMs"]=s.rtcCorrection;
    else d["rtcCorrectionMs"]=nullptr;
    d["pending"]=s.pending;
    d["saved"]=s.saved;
    if(d.overflowed()) return false;
    const size_t length=measureJson(d);
    return length<capacity && serializeJson(d,out,capacity)==length;
}

// Use the existing foreground read. Bracket a DS3231 seconds transition
// between two reads instead of subtracting stale whole-second strings.
// Never wait for a tick or perform I2C from the network worker.
DateTime recordingClockNow(){
    static int64_t previousAt=0, previousSync=0, nextCheck=0, lastWrite=-60000;
    static uint32_t previousSec=0;
    static bool awaitingReadback=false;
    const int64_t start=monotonic();
    DateTime t=rtc.now();
    const int64_t end=monotonic();
    if(start<nextCheck || !rtcReady || !t.isValid())return t;
    const State s=snapshot();
    if(!s.online || s.pending || !s.success || end-s.anchor>960000 || s.rtt>200){
        previousSec=0;nextCheck=end+500;return t;
    }
    const uint32_t sec=t.unixtime();
    const bool edge=previousSec && sec==previousSec+1 && previousSync==s.anchor &&
                    end-previousAt<=160;
    const int64_t left=previousAt;
    previousAt=start;previousSec=sec;previousSync=s.anchor;
    // A long foreground gap invalidates a previous decision. Reacquire
    // a transition before attempting an adjustment.
    if(!edge && (!s.observed || end-s.observed>15000 || s.reference!=s.anchor ||
                 awaitingReadback))return t;
    // Convert a trusted network instant to the same local civil representation
    // used in the counter's immutable records. Do not change the recording year.
    const int64_t ref=s.success+end-s.anchor;
    time_t utc=ref/1000;
    struct tm local{};
    if(!localtime_r(&utc,&local))return t;
    DateTime target(local.tm_year+1900,local.tm_mon+1,local.tm_mday,
                    local.tm_hour,local.tm_min,local.tm_sec);
    const uint32_t wanted=target.unixtime();
    const int64_t delta=(int64_t(sec)-wanted)*1000-ref%1000;
    const int64_t offset=edge ? delta+(end-left)/2 : s.offset;
    // Budget half the transition bracket and network round trip, plus
    // 5 ms handling and an estimated 100 ppm since the accepted reply.
    const int uncertainty=edge ? int((end-left+s.rtt+1)/2)+5+int((end-s.anchor)/10000) : s.error;
    const bool aligned=llabs(offset)+uncertainty<=400;
    const char* result=aligned?"Aligned":"Deferred";
    const int minute=t.hour()*60+t.minute();
    const bool lost=edge || ref%1000<=60 ? rtc.lostPower() : false;
    if(lost)result="RTC invalid";
    else if(llabs(offset)>10000 || t.year()!=recordingYear())result="Check RTC date/time";
    else if(awaitingReadback && !aligned)result="Check write";
    if(edge){
        portENTER_CRITICAL(&guard);
        state.offset=offset;state.error=uncertainty;state.observed=end;
        state.reference=s.anchor;state.recording=result;
        portEXIT_CRITICAL(&guard);
        awaitingReadback=false;
    }
    // Measurements remain available during shows. Writes are restricted to
    // quiet daytime minutes, far from opening, midnight and reset boundaries.
    if(lost || aligned || llabs(offset)>10000 || t.year()!=recordingYear() ||
       minute<360 || minute>=990 || !clockMaintenanceMinute(minute) ||
       end-lastWrite<60000 || !recordingBeamsQuiet()){
        nextCheck=end+5000;previousSec=0;return t;
    }
    if(ref%1000>60 || target.second()<12 || target.second()>47 ||
       sec/60!=wanted/60 || llabs(delta-offset)>1100 || end-start>30)return t;
    if(!countsReady() || officialShowNow() || !journalAllowsClockStep(wanted)){
        nextCheck=end+5000;previousSec=0;return t;
    }
    // Recheck the network generation, beam queue and phase at the write.
    const State current=snapshot();
    if(!current.online || current.pending || current.anchor!=s.anchor ||
       !recordingBeamsQuiet() || !recordingDecisionsIdle() || monotonic()-end>15)return t;
    lastWrite=end;
    rtc.adjust(target);
    DateTime readback=rtc.now();
    const bool ok=readback.isValid() && readback.unixtime()==wanted && !rtc.lostPower();
    previousSec=0;awaitingReadback=true;
    portENTER_CRITICAL(&guard);
    state.recording=ok?"Verifying":"Write failed";
    state.observed=0;state.rtcMs=0;
    if(ok){state.adjusted=ref;state.rtcCorrection=-offset;}
    portEXIT_CRITICAL(&guard);
    sampleRtc();
    return ok?readback:t;
}

void routes(){
    server.on("/timeStatus",HTTP_GET,[](AsyncWebServerRequest* r){
        char json[counterStatusCapacity];
        if(!formatTimeStatus(json,sizeof(json))){
            r->send(503,"text/plain","Time snapshot unavailable");
            return;
        }
        auto* response=r->beginResponse(200,"application/json",json);
        response->addHeader("Cache-Control","no-store");
        r->send(response);
    });
    server.on("/timeSettings",HTTP_POST,[](AsyncWebServerRequest* r){
        if(!r->hasHeader("X-Park-Time") || !r->hasParam("primary",true) || !r->hasParam("backup",true)){
            r->send(400,"text/plain","Use the time settings form.");return;
        }
        String a=r->getParam("primary",true)->value();
        String b=r->getParam("backup",true)->value();
        Servers pair{};
        a.toCharArray(pair.primary,sizeof(pair.primary));
        b.toCharArray(pair.backup,sizeof(pair.backup));
        if(a.length()!=strlen(pair.primary) || b.length()!=strlen(pair.backup) || !validPair(pair)){
            r->send(400,"text/plain","Enter two distinct IPv4 addresses or hostnames.");return;
        }
        portENTER_CRITICAL(&guard);
        bool busy=state.pending || !state.running;
        if(!busy){requested=pair;state.pending=true;}
        portEXIT_CRITICAL(&guard);
        if(busy)r->send(503,"text/plain","Time service busy or unavailable.");
        else r->send(202,"text/plain","Checking servers. Counting continues.");
    });
}
}

