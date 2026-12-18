#include "traffic/ClosedPassageAudit.h"
#ifdef CHECK_AUDIT_WORKER
#include "traffic/DeferredClosedPassageAudit.h"
#endif
#include <cassert>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
using namespace traffic;

// Files and flash are deliberately independent. Mutate each after recording.
struct MemoryCard {
    std::map<std::string,std::string> files;
    struct File {
        const std::string* data;size_t offset=0;
        explicit operator bool() const {return data;}
        size_t size() const {return data?data->size():0;}
        size_t read(uint8_t* out,size_t count) {
            count=std::min(count,size()-offset);
            if (count) memcpy(out,data->data()+offset,count);
            offset+=count;return count;
        }
        bool seek(size_t position){offset=position;return position<=size();}
        void close(){}
    };
    File open(const char* name,const char* mode) {
        assert(!strcmp(mode,"r"));auto it=files.find(name);return {it==files.end()?nullptr:&it->second};
    }
};
struct ReadOnlyFlash {
    std::vector<JournalRecord> records;
    bool read(unsigned offset,void* dst,size_t n) {
        const size_t i=(offset-journalHeaderBytes)/sizeof(JournalRecord);
        if (i>=records.size() || n!=sizeof(JournalRecord)) return false;
        memcpy(dst,&records[i],n);return true;
    }
    void add(CountRecord r,JournalEvent e) {
        JournalRecord j{};j.magic=0x4d53424a;j.schema=2;j.commit=journalCommit;
        j.sequence=10+records.size();j.counts=r;j.event=e;
        j.counts.checksum=countChecksum(j.counts);
        j.checksum=journalHash(&j,offsetof(JournalRecord,checksum));records.push_back(j);
    }
};

int main(int argc,char** argv) {
    bool gate=argc>1 && std::string(argv[1])=="GC";
    const char* root=gate?"GC":"CC";
    std::string folder=std::string("/")+root+"/2026/";
    std::string log=folder+(gate?"ExitLog.csv":"EnterLog.csv");
    ReadOnlyFlash flash; MemoryCard sd;
    CountRecord close{};close.magic=0x4d534232;close.sequence=1;close.date=20261205;
    close.showResetDate=close.date;close.officialComplete=1;
    JournalEvent e{};e.kind=3;flash.add(close,e);
    // Optional path exercises the actual SD exports, using modelled flash inputs.
    if (argc==3) {
        for (std::string name:{"ExitLog.csv","ClosedCounts-20261205.bin","ShowSummary.csv","ShowSummaryBuckets.csv"}) {
            std::ifstream f(std::string(argv[2])+"/"+name,std::ios::binary);assert(f);
            sd.files[folder+name]=std::string(std::istreambuf_iterator<char>(f),{});
        }
        std::string data=sd.files.at(log);
        unsigned p=0;size_t pos=0;
        while ((pos=data.find("2026-12-05 ",pos))!=std::string::npos) {
            unsigned h,m,s,ms,num,ab,gap;char occupancy[32];
            assert(sscanf(data.c_str()+pos,"2026-12-05 %u:%u:%u, %u, %u, %31[^,], %u, %u",
                &h,&m,&s,&ms,&num,occupancy,&ab,&gap)==8 && num==++p);
            e.kind=1;e.localEpoch=1796428800U+3600*h+60*m+s;e.passageMs=ms;e.followMs=ab;e.betweenMs=gap;
            ++close.official[h];flash.add(close,e);pos+=11;
        }
        assert(p==1007);
        memcpy(&close,sd.files.at(folder+"ClosedCounts-20261205.bin").data(),sizeof(close));
        e.kind=3;flash.add(close,e);
    } else {
        sd.files[log]="header\r\n";
        for (unsigned n=1;n<=2;++n) {
            e.kind=1;e.localEpoch=1796428800U+17*3600+n;e.passageMs=200;e.followMs=100;e.betweenMs=n;
            e.beforeShow=close.show;e.beforeDaily=close.daily;
            ++close.official[17];++close.hourly[17];++close.daily;++close.show;flash.add(close,e);
            sd.files[log]+="2026-12-05 17:00:0"+std::to_string(n)+", 200, "+std::to_string(n)+
                (gate?", unknown":"")+", 100, "+std::to_string(n)+"\r\n";
        }
        close.checksum=countChecksum(close);
        sd.files[folder+"ClosedCounts-20261205.bin"]=std::string(reinterpret_cast<char*>(&close),sizeof(close));
        sd.files[folder+"ShowSummary.csv"]=std::string(NightlyCsv::cumulative)+"\n2026-12-05,9,0,2,2,2,2,2,2,2,,0\n";
        sd.files[folder+"ShowSummaryBuckets.csv"]=std::string(NightlyCsv::buckets)+"\n2026-12-05,9,2,0,0,0,0,2,2,,0\n";
    }
    e.kind=8;flash.add(close,e);
    CountRecord current{};current.magic=close.magic;current.sequence=close.sequence+1;current.show=close.show;
    current.date=20261206;current.officialComplete=1;e.kind=3;flash.add(current,e);
    ClosedPassageRange job={{10,0},{flash.records.back().sequence,0},10,flash.records.back().sequence,20261206,1,2026,root};
    auto verify=[&]{return auditClosedPassages(flash,sd,job);};
    assert(verify());
    std::string hourly=folder+(gate?"GateHourlyData.csv":"HourlyData.csv");
    if (argc==2) {
        // DAY_CLOSE_UNCONFIRMED has no clean receipt. The passage CSV,
        // both summaries, all official hours, reset and close must agree.
        std::string header="Date",values="2026-12-05";
        for (unsigned h=0;h<24;++h) {
            header+=std::string(",Hr ")+(h<10?"0":"")+std::to_string(h);
            values+=","+std::to_string(close.official[h]);
        }
        const std::string good=header+"\r\n"+values+"\n";
        DayCloseProof proof{};
        auto prove=[&]{return auditClosedPassages(flash,sd,job,&proof);};
        assert(!prove());
        sd.files[hourly]=good;assert(prove());
        const auto& text=sd.files[log];
        assert(proof.end==text.size() && proof.length==text.size()-text.find('\n',text.find('\n')+1)-1 &&
               journalHash(text.data()+proof.end-proof.length,proof.length)==proof.hash);
        sd.files[hourly]=good+values+"\n";assert(!prove());
        sd.files[hourly]=good.substr(0,good.size()-1);assert(!prove());
        sd.files[hourly]=good;sd.files[hourly][good.size()-2]='1';assert(!prove());
        sd.files[hourly]=good;
        auto reject=[&](unsigned i,auto mutate){
            auto& r=flash.records.at(i);
            const auto saved=r; mutate(r);
            r.counts.checksum=countChecksum(r.counts);
            r.checksum=journalHash(&r,offsetof(JournalRecord,checksum));
            assert(validJournalRecord(r) && !prove());
            r=saved;
        };
        reject(0,[](JournalRecord& r){r.counts.showResetDate=0;});
        reject(1,[](JournalRecord& r){++r.event.beforeShow;});
        reject(1,[](JournalRecord& r){++r.event.beforeDaily;});
        reject(1,[](JournalRecord& r){r.event.flags=1;});
        reject(2,[](JournalRecord& r){r.reserved=1;});
        reject(2,[](JournalRecord& r){r.event.kind=6;});
        reject(3,[](JournalRecord& r){r.event.flags=2;});
        reject(3,[](JournalRecord& r){r.event.kind=3;});
        reject(4,[](JournalRecord& r){++r.counts.show;});
        reject(4,[](JournalRecord& r){r.counts.official[17]=1;});
        reject(4,[](JournalRecord& r){r.counts.showResetDate=r.counts.date;});
        assert(prove());
        // An inherited balance is unchanged from the first checkpoint
        // through the next midnight. The earlier single-row mutation fails.
        auto inherited=flash;
        for(auto& r:inherited.records){
            r.reserved=1;
            r.checksum=journalHash(&r,offsetof(JournalRecord,checksum));
        }
        assert(auditHeldShows(inherited,sd,job,proof));
        // Two consecutive complete shows share the midnight checkpoint.
        auto two=flash;auto card=sd;auto range=job;
        for(unsigned i=0;i<5;++i) {
            auto r=flash.records[i];
            ++r.counts.date;if(r.counts.showResetDate)++r.counts.showResetDate;
            r.counts.show+=2;r.event.beforeShow+=2;r.event.localEpoch+=86400;
            two.add(r.counts,r.event);
        }
        const auto saved=two.records[8].counts;
        card.files[folder+"ClosedCounts-20261206.bin"]=std::string(reinterpret_cast<const char*>(&saved),sizeof(saved));
        for(auto path:{log,hourly,folder+"ShowSummary.csv",folder+"ShowSummaryBuckets.csv"}){
            auto rows=sd.files[path].substr(sd.files[path].find("2026-12-05"));
            for(auto pos=rows.find("2026-12-05");pos!=std::string::npos;pos=rows.find("2026-12-05"))
                rows[pos+9]='6';
            if(path!=log && path!=hourly)rows[rows.find(",,0")-1]='4';
            card.files[path]+=rows;
        }
        range.through=range.bankLast[0]=two.records.back().sequence;range.today=20261207;
        assert(auditHeldShows(two,card,range,proof));
        card.files[folder+"ClosedCounts-20261205.bin"].clear();
        assert(!auditHeldShows(two,card,range,proof));
        card.files[folder+"ClosedCounts-20261205.bin"]=sd.files[folder+"ClosedCounts-20261205.bin"];
        card.files[hourly]=good;
        assert(!auditHeldShows(two,card,range,proof));
    }
    // The card holding that history must also contain this session marker,
    // the original tail and the current snapshot in either alternating slot.
    auto marker=flash.records.front();marker.event.kind=7;marker.sequence=1;
    marker.checksum=journalHash(&marker,offsetof(JournalRecord,checksum));
    std::string markerPath=folder+"TrafficJournal/0000000001.bin";
    sd.files[markerPath]=std::string(reinterpret_cast<char*>(&marker),sizeof(marker));
    const auto snapshot=flash.records.back().counts;
    sd.files[folder+"CountState.b"]=std::string(reinterpret_cast<const char*>(&snapshot),sizeof(snapshot));
    const auto& csv=sd.files.at(log);auto end=static_cast<uint32_t>(csv.size());
    ClosedPassageCard witnesses={marker.counts.date,end,8,journalHash(csv.data()+end-8,8),snapshot};
    assert(auditCardWitnesses(sd,job,witnesses));
#ifdef CHECK_AUDIT_WORKER
    DeferredClosedPassageAudit<ReadOnlyFlash,MemoryCard> worker(flash,sd);
    worker.start(job,witnesses);assert(!worker.busy() && !worker.result());
    allowAuditTask=true;worker.start(job,witnesses);assert(worker.busy());
    runAuditTask();assert(!worker.busy() && worker.result());
    if (argc==2) {
        DayCloseProof proof{};
        worker.start(job,witnesses,true);runAuditTask();
        assert(worker.result(&proof) && proof.end==end && proof.length);
        auto good=sd.files[hourly];sd.files.erase(hourly);
        worker.start(job,witnesses,true);runAuditTask();assert(!worker.result(&proof));
        sd.files[hourly]=good;
    }
#endif
    ++witnesses.tailHash;assert(!auditCardWitnesses(sd,job,witnesses));--witnesses.tailHash;
    sd.files[markerPath][30]^=1;assert(!auditCardWitnesses(sd,job,witnesses));sd.files[markerPath][30]^=1;
    sd.files[folder+"CountState.b"][30]^=1;assert(!auditCardWitnesses(sd,job,witnesses));
    auto original=sd.files;auto& rows=sd.files[log];
    const size_t at=rows.find("2026-12-05 ");assert(at!=std::string::npos);
    const auto line=rows.substr(at,rows.find('\n',at)-at+1);
    rows.erase(at,line.size());assert(!verify());sd.files=original;
    sd.files[log]+=line;assert(!verify());sd.files=original;
    sd.files[log][at+18]^=1;assert(!verify());sd.files=original;
    sd.files[folder+"ClosedCounts-20261205.bin"][48]^=1;assert(!verify());sd.files=original;
    sd.files[folder+"ShowSummaryBuckets.csv"]+="2026-12-05,9,0,0,0,0,0,0,0,,0\n";assert(!verify());
    sd.files=original;sd.files.erase(folder+"ShowSummary.csv");assert(!verify());
    sd.files=original;flash.records[1].checksum^=1;assert(!verify());
}
