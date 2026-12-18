#pragma once
#include "JournalStore.h"
#include "NightlyCsv.h"
#include <stdio.h>
#include <time.h>
#include <initializer_list>

namespace traffic {
// Only immutable, closed records inside these captured bank generations are read.
// The owner postpones bank reclamation until the worker returns.
struct ClosedPassageRange {
    uint32_t bankFirst[2], bankLast[2], first, through, today, floor;
    unsigned year;
    const char* root;
};

struct ClosedPassageCard {
    uint32_t sessionDate,tailEnd,tailLength,tailHash;
    CountRecord current;
};

template<class FS> bool auditCardWitnesses(FS& fs,const ClosedPassageRange& range,const ClosedPassageCard& card) {
    char path[96];
    snprintf(path,sizeof(path),"/%s/%u/TrafficJournal/%010lu.bin",range.root,range.year,(unsigned long)range.floor);
    auto markerFile=fs.open(path,"r");
    JournalRecord marker{};
    if (!markerFile || markerFile.size()!=sizeof(marker) ||
        markerFile.read(reinterpret_cast<uint8_t*>(&marker),sizeof(marker))!=sizeof(marker) ||
        !validJournalRecord(marker) || marker.sequence!=range.floor || marker.event.kind!=7 ||
        marker.counts.date!=card.sessionDate) return false;
    markerFile.close();
    if (card.tailLength) {
        uint8_t actual[128];
        snprintf(path,sizeof(path),"/%s/%u/%sLog.csv",range.root,range.year,!strcmp(range.root,"GC")?"Exit":"Enter");
        auto log=fs.open(path,"r");
        if (!log || card.tailLength>sizeof(actual) || card.tailEnd<card.tailLength || log.size()<card.tailEnd ||
            !log.seek(card.tailEnd-card.tailLength) || log.read(actual,card.tailLength)!=card.tailLength ||
            journalHash(actual,card.tailLength)!=card.tailHash) return false;
    }
    for (char slot: {'a','b'}) {
        snprintf(path,sizeof(path),"/%s/%u/CountState.%c",range.root,range.year,slot);
        auto f=fs.open(path,"r");
        CountRecord saved{};
        if (f && f.size()==sizeof(saved) && f.read(reinterpret_cast<uint8_t*>(&saved),sizeof(saved))==sizeof(saved) &&
            validCountRecord(saved) && !memcmp(&saved,&card.current,sizeof(saved))) return true;
    }
    return false;
}

template<class File> class AuditLines {
    File& file;
    size_t remaining, index=0, used=0;
    uint64_t consumed=0;
    uint8_t buffer[512];
public:
    explicit AuditLines(File& f) : file(f), remaining(f.size()) {}
    bool crlf=false;
    uint64_t position() const {return consumed;}
    // An unterminated, oversized or unreadable row cannot establish a match.
    int next(char* row, size_t capacity) {
        size_t n=0;
        for (;;) {
            if (index==used) {
                if (!remaining) return n ? -1 : 0;
                size_t wanted=remaining<sizeof(buffer)?remaining:sizeof(buffer);
                used=file.read(buffer,wanted);
                if (used!=wanted) return -1;
                remaining-=used;index=0;
            }
            const char c=static_cast<char>(buffer[index++]);
            ++consumed;
            if (c=='\n') {
                crlf=n && row[n-1]=='\r';
                if (crlf) --n;
                row[n]=0;return 1;
            }
            if (!c || n+1>=capacity) return -1;
            row[n++]=c;
        }
    }
};

inline bool passageRowMatches(const JournalRecord& r, const char* row, bool gate, uint32_t ordinal) {
    const time_t t=r.event.localEpoch; // RTC wall time is encoded without a timezone offset.
    struct tm wall{};
    char stamp[24], prefix[80], suffix[48];
    if (!gmtime_r(&t,&wall) || !strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M:%S",&wall) ||
        r.counts.date!=uint32_t((wall.tm_year+1900)*10000+(wall.tm_mon+1)*100+wall.tm_mday)) return false;
    snprintf(prefix,sizeof(prefix),"%s, %lu, %lu, ",stamp,(unsigned long)r.event.passageMs,(unsigned long)ordinal);
    if (strncmp(row,prefix,strlen(prefix))) return false;
    row+=strlen(prefix);
    if (gate) {
        // Occupancy depends on the peer's last message. Flash does not store it.
        if (!strncmp(row,"unknown",7)) row+=7;
        else {
            if (*row=='-') ++row;
            if (*row<'0' || *row>'9') return false;
            while (*row>='0' && *row<='9') ++row;
        }
        if (strncmp(row,", ",2)) return false;
        row+=2;
    }
    snprintf(suffix,sizeof(suffix),"%lu, %lu",(unsigned long)r.event.followMs,(unsigned long)r.event.betweenMs);
    return !strcmp(row,suffix);
}

// Compare the official columns, including the complete daily and season totals.
// Adjacent dates can continue to be appended while an earlier day is verified.
template<class FS> bool auditReport(FS& fs,const char* path,const CountRecord& counts,
                                    const char* date,bool buckets) {
    auto file=fs.open(path,"r");
    if (!file) return false;
    AuditLines<decltype(file)> lines(file);
    char row[192];
    if (lines.next(row,sizeof(row))!=1 || strcmp(row,buckets?NightlyCsv::buckets:NightlyCsv::cumulative)) return false;
    uint32_t early=0,late=0,total=0;
    for (unsigned i=0;i<24;++i) {
        if (i<17) early+=counts.official[i];
        if (i>=21) late+=counts.official[i];
        total+=counts.official[i];
    }
    uint32_t expected[8]={};
    unsigned n=0;
    if (!buckets) expected[n++]=early;
    uint32_t cumulative=0;
    for (unsigned i=17;i<=20;++i) {
        cumulative+=counts.official[i];expected[n++]=buckets?counts.official[i]:cumulative;
    }
    expected[n++]=buckets?late:total;expected[n++]=total;expected[n++]=counts.show;
    bool found=false;
    int result;
    while ((result=lines.next(row,sizeof(row)))==1) {
        if (strncmp(row,date,10) || row[10]!=',') continue;
        if (found) return false;
        found=true;
        const char* p=strchr(row+11,',');
        if (!p) return false;
        for (unsigned i=0;i<n;++i) {
            char field[20];
            const int len=snprintf(field,sizeof(field),",%lu,",(unsigned long)expected[i]);
            if (strncmp(p,field,len)) return false;
            p+=len-1;
        }
    }
    return result==0 && found;
}

// A missing close receipt needs independent proof of the hourly export too.
// Compare all 24 official bins. Live hourly counts also include patrol vehicles.
template<class FS> bool auditHourly(FS& fs,const char* path,const CountRecord& counts,const char* date) {
    auto file=fs.open(path,"r");
    if (!file) return false;
    AuditLines<decltype(file)> lines(file);
    char row[288];
    if (lines.next(row,sizeof(row))!=1 || strncmp(row,"Date",4)) return false;
    const char* p=row+4;
    for (unsigned i=0;i<24;++i) {
        char label[8];
        snprintf(label,sizeof(label),",Hr %02u",i);
        if (strncmp(p,label,6)) return false;
        p+=6;
    }
    if (*p) return false;
    int result;
    bool found=false;
    while ((result=lines.next(row,sizeof(row)))==1) {
        if (strncmp(row,date,10)) continue;
        if (found) return false;
        found=true;p=row+10;
        for (auto value:counts.official) {
            char field[16];
            const int n=snprintf(field,sizeof(field),",%lu",(unsigned long)value);
            if (strncmp(p,field,n)) return false;
            p+=n;
        }
        if (*p) return false;
    }
    return result==0 && found;
}

// A preboot gap can rely on a later clean receipt. When the receipt itself
// is missing, require a full close and return a new byte-exact CSV witness.
struct DayCloseProof {uint32_t end,length,hash;};

template<class Flash, class FS> bool auditClosedPassages(Flash& flash, FS& fs, const ClosedPassageRange& range,
                                                        DayCloseProof* proof=nullptr) {
    const bool gate=!strcmp(range.root,"GC");
    if ((!gate && strcmp(range.root,"CC")) || !range.first || range.first<range.floor ||
        range.first>range.through || !countDateValid(range.today)) return false;
    char path[80];
    snprintf(path,sizeof(path),"/%s/%u/%sLog.csv",range.root,range.year,gate?"Exit":"Enter");
    auto file=fs.open(path,"r");
    if (!file) return false;
    AuditLines<decltype(file)> lines(file);
    CountRecord close{};
    uint32_t next=range.first, ordinal=0, day=0, hours[24]{};
    bool rolled=false, reset=false, sealed=false;
    uint32_t season=0,carried=0;
    DayCloseProof tail{};
    char row[192], dateText[12]{};
    const unsigned older=range.bankFirst[1] && (!range.bankFirst[0] || range.bankFirst[1]<range.bankFirst[0]) ? 1:0;
    for (unsigned i=0;i<2 && next<=range.through;++i) {
        unsigned bank=older^i;
        if (!range.bankFirst[bank] || range.bankLast[bank]<next) continue;
        for (unsigned slot=0;slot<journalSlots && next<=range.bankLast[bank] && next<=range.through;++slot) {
            JournalRecord r{};
            if (!flash.read(bank*journalBankBytes+journalHeaderBytes+slot*sizeof(r),&r,sizeof(r))) return false;
            if (r.commit!=journalCommit) continue;
            if (!validJournalRecord(r)) return false;
            if (r.sequence<range.first) continue;
            // A repeated schema-2 balance is metadata. Never accept a
            // change in it, or a kind-2 undated event, as a dated passage.
            if (next==range.first && r.schema==2 && r.event.kind==3) carried=r.reserved;
            if (r.sequence!=next++ || r.reserved!=carried || (r.event.kind!=1 && r.event.kind!=3 && r.event.kind!=8) ||
                !r.counts.officialComplete || r.counts.date/10000!=range.year) return false;
            if (!day) {
                day=r.counts.date;
                season=r.counts.show;
                if (proof && r.event.kind!=3) return false; // Need a baseline before any official passage.
                if (day>=range.today) return false;
                snprintf(dateText,sizeof(dateText),"%04u-%02u-%02u",range.year%10000,
                         unsigned(day/100%100),unsigned(day%100));
            }
            if (proof && r.event.flags) return false; // Beam drops or a clock gap.
            if (r.counts.date!=day) {
                // Only zero-official new-day checkpoints may follow the closed show.
                if (r.counts.date<=day || r.counts.date!=range.today || r.event.kind!=3) return false;
                for (auto count:r.counts.official) if (count) return false;
                if (proof && (r.counts.show!=season || r.counts.showResetDate)) return false;
                rolled=true;continue;
            }
            if (rolled || (r.event.kind==8 && r.event.flags)) return false;
            if (proof) {
                // A live-only checkpoint may change daily counts. Only a logged
                // passage can advance the season, and it needs a later close.
                if (r.event.kind==3 && r.counts.showResetDate==day && !r.counts.daily && !ordinal) reset=true;
                if (r.event.kind==1) {
                    if (!reset || r.event.beforeShow!=season || r.event.beforeDaily!=close.daily ||
                        r.counts.daily!=close.daily+1) return false;
                    ++season;sealed=false;
                }
                if (r.event.kind==8) sealed=true;
                if (r.counts.show!=season || (reset && r.counts.showResetDate!=day)) return false;
            }
            close=r.counts;
            if (r.event.kind==1) {
                struct tm wall{};
                const time_t t=r.event.localEpoch;
                if (!gmtime_r(&t,&wall)) return false;
                ++hours[wall.tm_hour];++ordinal;
                int result;
                do {result=lines.next(row,sizeof(row));} while (result==1 && ordinal==1 && strncmp(row,dateText,10));
                if (result!=1 || !passageRowMatches(r,row,gate,ordinal)) return false;
                if (proof) {
                    size_t length=strlen(row);
                    if (length+2>128 || lines.position()>UINT32_MAX) return false;
                    if (lines.crlf) row[length++]='\r';
                    row[length++]='\n';
                    tail={uint32_t(lines.position()),uint32_t(length),journalHash(row,length)};
                }
            }
            if (memcmp(hours,r.counts.official,sizeof(hours))) return false;
        }
    }
    if (next-1!=range.through || !ordinal || !rolled || close.showResetDate!=day) return false;
    int result;
    while ((result=lines.next(row,sizeof(row)))==1) if (!strncmp(row,dateText,10)) return false;
    if (result<0) return false;
    file.close();
    snprintf(path,sizeof(path),"/%s/%u/ClosedCounts-%08lu.bin",range.root,range.year,(unsigned long)day);
    auto checkpoint=fs.open(path,"r");
    CountRecord saved{};
    // Snapshot sequence numbers may differ across SD and flash checkpoints.
    constexpr size_t offset=offsetof(CountRecord,date);
    const bool same=checkpoint && checkpoint.size()==sizeof(saved) &&
        checkpoint.read(reinterpret_cast<uint8_t*>(&saved),sizeof(saved))==sizeof(saved) &&
        validCountRecord(saved) && !memcmp(&saved.date,&close.date,offsetof(CountRecord,checksum)-offset);
    checkpoint.close();
    if (!same) return false;
    for (bool buckets:{false,true}) {
        snprintf(path,sizeof(path),"/%s/%u/ShowSummary%s.csv",range.root,range.year,buckets?"Buckets":"");
        if (!auditReport(fs,path,saved,dateText,buckets)) return false;
    }
    if (proof) {
        if (!sealed || !tail.length) return false;
        snprintf(path,sizeof(path),"/%s/%u/%sHourlyData.csv",range.root,range.year,gate?"Gate":"");
        if (!auditHourly(fs,path,saved,dateText)) return false;
        *proof=tail;
    }
    return true;
}

// A probe may have held several shows. Split at each midnight checkpoint.
// The same record must prove the previous season balance and supply the
// next day's starting balance. No partial range grants a release receipt.
template<class Flash,class FS> bool auditHeldShows(Flash& flash, FS& fs,
        const ClosedPassageRange& range, DayCloseProof& proof) {
    ClosedPassageRange part=range;
    uint32_t day=0,next=range.first;
    unsigned completed=0;
    DayCloseProof tail{};
    const unsigned older=range.bankFirst[1] && (!range.bankFirst[0] ||
        range.bankFirst[1]<range.bankFirst[0]) ? 1:0;
    for (unsigned i=0;i<2 && next<=range.through;++i) {
        const unsigned bank=older^i;
        if (!range.bankFirst[bank] || range.bankLast[bank]<next) continue;
        for (unsigned slot=0;slot<journalSlots && next<=range.bankLast[bank] && next<=range.through;++slot) {
            JournalRecord r{};
            if (!flash.read(bank*journalBankBytes+journalHeaderBytes+slot*sizeof(r),&r,sizeof(r))) return false;
            if (r.commit!=journalCommit) continue;
            if (!validJournalRecord(r)) return false;
            if (r.sequence<range.first) continue;
            if (r.sequence!=next++ || r.counts.date>range.today) return false;
            if (!day) day=r.counts.date;
            if (day==r.counts.date) continue;
            if (r.counts.date<day || ++completed>4) return false;
            part.today=r.counts.date;
            // Include every patrol checkpoint on the current day in the final audit.
            part.through=part.today==range.today ? range.through : r.sequence;
            if (!auditClosedPassages(flash,fs,part,&tail)) return false;
            if (part.today==range.today) {proof=tail;return true;}
            part.first=r.sequence;
            day=part.today;
        }
    }
    return false;
}
}
