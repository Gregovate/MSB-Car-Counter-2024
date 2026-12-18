#pragma once
#include <stdint.h>
#include <string.h>

class DateTime;
namespace parkTime {
DateTime recordingClockNow();
struct Servers { char primary[96], backup[96]; };
constexpr Servers defaults={"192.168.3.1","time.cloudflare.com"};

// Accept IPv4 or DNS labels only. No URLs, ports, empty labels or truncation.
inline bool validHost(const char* h) {
    if(!h || !*h || strlen(h)>=sizeof(defaults.primary))return false;
    unsigned length=0, dots=0, part=0;
    bool numeric=true, badIp=false;
    for(const char* p=h;;++p){
        char c=*p;
        if(!c || c=='.'){
            if(!length || p[-1]=='-')return false;
            if(length>3 || part>255 || (length>1 && p[-int(length)]=='0'))badIp=true;
            if(!c)break;
            length=part=0;++dots;
        } else {
            if(c>='0' && c<='9')part=part*10+c-'0';
            else if((c>='a' && c<='z') || (c>='A' && c<='Z') || (length && c=='-'))numeric=false;
            else return false;
            if(++length>63)return false;
        }
    }
    return !numeric || (!badIp && dots==3 && strcmp(h,"0.0.0.0") && strcmp(h,"255.255.255.255"));
}
inline uint32_t ntpWord(const uint8_t* b){
    return uint32_t(b[0])<<24 | uint32_t(b[1])<<16 | uint32_t(b[2])<<8 | b[3];
}
// Require a synchronized server reply to this exact query. Unfold the
// 2036 rollover within the supported 32-bit ESP time range.
inline int64_t replyMs(const uint8_t* b,int n,const uint8_t* token,unsigned rtt){
    if(n<48 || rtt>1500 || (b[0]>>6)==3 || (b[0]&7)!=4 ||
       ((b[0]>>3)&7)<3 || ((b[0]>>3)&7)>4 || !b[1] || b[1]>15 ||
       memcmp(b+24,token,8) || !ntpWord(b+40))return 0;
    const uint32_t secs=ntpWord(b+40)-2208988800U;
    if(secs<1767225600U || secs>=2147483646U)return 0;
    return int64_t(secs)*1000 + ((uint64_t(ntpWord(b+44))*1000)>>32) + rtt/2;
}
void begin();
void sampleRtc();
bool formatTimeStatus(char* out, size_t capacity);
void routes();
}
