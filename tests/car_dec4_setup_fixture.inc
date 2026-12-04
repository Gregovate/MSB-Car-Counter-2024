// Include the real boot entry against in-memory production card, flash and NVS.
#define main flash_store_regressions
#include "journal_store_test.cpp"
#undef main
#include "traffic/CarDec4Boot.h"
#include "traffic/CleanNightReceipt.h"
#include <string>
using Bytes=std::vector<uint8_t>;
std::map<std::string,Bytes> card;
std::map<std::string,uint32_t> prefs;
int day=4, hour=10;
bool sdOK=true, markerOK=true, rtcReady=true, nvsOK=true, incident=false;
struct DateTime {
    bool isValid() const{return true;} int year() const{return 2026;} int month() const{return 12;}
    int day() const{return ::day;}int hour() const{return ::hour;}int minute() const{return 0;}
    uint32_t unixtime() const{return 1796400000;}
};
struct {DateTime now(){return {};}bool lostPower(){return false;}}rtc;
bool productionActive(){return true;} bool productionCardMatches(){return markerOK;}
struct {template<class... T>void printf(const char*,T...) {}} Serial;
void delay(unsigned) {}
int SPI=0, PIN_SPI_CS=5;
const char* FILE_READ="r";
struct File {
    Bytes data;operator bool() const{return !data.empty();}size_t size()const{return data.size();}
    size_t read(uint8_t* p,size_t n){n=std::min(n,size());memcpy(p,data.data(),n);return n;}
};
struct {bool begin(int,int,int){return sdOK;}
    File open(const char* p,const char* mode){assert(mode==FILE_READ);auto it=card.find(p);return {it!=card.end()?it->second:Bytes{}};}
} SD;
File recordingOpen(const char* path,const char* mode){return SD.open(path,mode);}
struct Preferences {
    std::string ns;bool begin(const char* key,bool){ns=key;return nvsOK;}
    bool isKey(const char* k){return ns=="traffic-sdguard"?incident:prefs.count(k);}
    uint32_t getUInt(const char* k,uint32_t d){return prefs.count(k)?prefs[k]:d;}
    bool getBool(const char* k,bool d){return getUInt(k,d);}
    size_t putUInt(const char* k,uint32_t v){prefs[k]=v;return sizeof(v);}
    size_t putBool(const char* k,bool v){prefs[k]=v;return sizeof(v);}
    size_t getBytes(const char*,void* p,size_t n){CleanNightReceipt r;r.incident=1;
        r.checksum=journalHash(&r,offsetof(CleanNightReceipt,checksum));
        assert(n==sizeof(r));memcpy(p,&r,n);return n;}
};
Flash device;
namespace traffic {
struct Esp32JournalPartition {
    bool begin(){return true;}
    bool read(uint32_t o,void* p,size_t n){return device.read(o,p,n);}
    bool write(uint32_t o,const void* p,size_t n){return device.write(o,p,n);}
    bool erase(uint32_t o,size_t n){return device.erase(o,n);}
};}
#include "../src/services/CarDec4Boot.cpp"
void save(const char* path,const CountRecord& c){
    const auto* p=reinterpret_cast<const uint8_t*>(&c);card[path]=Bytes(p,p+sizeof(c));
}
int main(){
    CountRecord closed=showCounts(460);closed.date=20261203;closed.show=4420;closed.checksum=countChecksum(closed);
    CountRecord live=closed;live.date=20261204;++live.sequence;live.daily=0;
    memset(live.hourly,0,sizeof(live.hourly));memset(live.official,0,sizeof(live.official));live.checksum=countChecksum(live);
    save("/CC/2026/ClosedCounts-20261203.bin",closed);save("/CC/2026/CountState.a",closed);save("/CC/2026/CountState.b",live);
    card["/CC/2026/EnterLog.csv"]=Bytes(10000,'x');
    JournalStore<Flash> setup(device);assert(setup.open(true));JournalEvent e{};e.kind=1;
    for(int i=0;i<2200;++i)assert(setup.append(e,closed)==JournalAppend::Durable);
    e.kind=3;assert(setup.append(e,live)==JournalAppend::Durable);
    const auto before=device.bytes;const auto original=card;
    for(int reason=0;reason<8;++reason){
        day=reason==0?5:4;hour=reason==1?17:10;sdOK=reason!=2;markerOK=reason!=3;incident=reason==4;nvsOK=reason!=5;
        if(reason==6)card.erase("/CC/2026/ClosedCounts-20261203.bin");
        if(reason==7)card["/CC/2026/CountState.b"][0]^=1;
        serviceCarDec4Boot();assert(before==device.bytes && prefs.empty());card=original;
    }
    serviceCarDec4Boot();assert(std::string(carDec4BootStatus())=="COMPLETED");
    assert(setup.open(true) && setup.availableSlots()==3249 && !memcmp(setup.snapshot(),&live,sizeof(live)));
    assert(card==original && prefs["done"]==1 && prefs["through"]==2201);
    const auto after=device.bytes;serviceCarDec4Boot();
    assert(std::string(carDec4BootStatus())=="ALREADY_COMPLETED" && after==device.bytes && original==card);
}
