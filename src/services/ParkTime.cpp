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
int64_t query(const char* host){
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
            return replyMs(packet,n,token,unsigned(monotonic()-start));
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
            int64_t target=wifi ? query(config.primary) : 0;
            bool backup=!target;
            if(wifi && backup && !snapshot().pending)target=query(config.backup);
            State before=snapshot();
            if(before.pending)continue;
            int64_t old=systemMs();
            bool known=old>=1767225600000LL;
            bool ok=target && setSystem(target);
            // RTC is never written by NTP. Even a bad server date cannot
            // move a reset, a queued passage or a season directory.
            bool fallback=false;
            if(!ok && before.rtcMs && monotonic()-before.sampled<15000)
                fallback=setSystem(rtcEstimate(before));
            portENTER_CRITICAL(&guard);
            state.online=ok;
            state.fallback=fallback;
            if(ok){
                state.success=target;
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
    d["pending"]=s.pending;
    d["saved"]=s.saved;
    if(d.overflowed()) return false;
    const size_t length=measureJson(d);
    return length<capacity && serializeJson(d,out,capacity)==length;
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

