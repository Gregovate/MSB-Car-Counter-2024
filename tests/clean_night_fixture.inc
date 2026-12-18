#define main journal_store_tests
#include "journal_store_test.cpp"
#undef main
#include "traffic/CleanNightReceipt.h"
#include "traffic/ClosedPassageAudit.h"
#include <string>
#include <cstdio>
using String=std::string;
const char* topic_base_path="msb/traffic/Test";
Flash flash;JournalStore<Flash> journal(flash);
uint32_t bootId=28; unsigned minute=1,currentTimeMinute=1,ticks=0;
bool opened=true,sdAvailable=true,rtcReady=true,baseline=true,persistOK=true;
const char* archiveHealth="";const char* health="";const char* lastPublish="";
unsigned millis(){return ticks+=101;}
bool productionActive(){return true;} bool countsReady(){return baseline;}bool productionCardMatches(){return sdAvailable;}
bool trafficJournalDurable(){return true;} bool persistCountState(){return persistOK;} bool verifyCurrentSDCheckpoint(){return persistOK;}
const char* root(){return "GC";} const char* storeHealth(){return "OK";}
struct Clock {bool isValid() const{return true;}int year() const{return 2026;}
int month() const{return 12;}int day() const{return 4;}unsigned hour() const{return ::minute/60;}
unsigned minute() const{return ::minute%60;}
unsigned long unixtime() const{return 42;}};
struct {Clock now(){return {};} bool lostPower(){return false;}} rtc;
int recordingYear(){return 2026;}
struct {unsigned floor=1,date=20261201;} session;
uint32_t esp_random(){return 992;}
void publishMQTT(const char*,const char* payload,bool){lastPublish=payload;}
const char* storageCardHealth(const char*);
void noteStorageIncident(const char*);
#define FILE_READ "r"
const char* seasonFolder="/GC/2026";
std::string csv;unsigned opens=0;bool tailOk=true;
struct File {
 size_t pos=0;operator bool() const{return tailOk;} size_t size()const{return csv.size();}
 bool seek(size_t n){pos=n;return n<=csv.size();}
 size_t read(uint8_t* out,size_t n){size_t take=std::min(n,csv.size()-pos);memcpy(out,csv.data()+pos,take);return take;}
 void close(){}
};
File recordingOpen(const String&,const char*){++opens;return {};}
std::vector<uint8_t> nvs; bool nvsOK=true;
struct Preferences {
 bool begin(const char*,bool){return nvsOK;}bool isKey(const char*){return !nvs.empty();}
 size_t getBytes(const char*,void* p,size_t n){
   if(!nvsOK || nvs.size()!=n) return 0;
   memcpy(p,nvs.data(),n);return n;}
 size_t putBytes(const char*,const void* p,size_t n){
   if(!nvsOK)return 0;
   auto* bytes=static_cast<const uint8_t*>(p);nvs.assign(bytes,bytes+n);return n;}
};
const unsigned showStartMin=1020;
bool officialShowNow(){return false;}
bool hourlyBusy=false;
bool hourlyCsvBusy(){return hourlyBusy;}
void publishTrafficJournalHealth(){}
struct {
    unsigned starts=0;
    bool pass=false, held=false;
    bool busy(){return held;}
    bool strict=false;
    void start(const ClosedPassageRange&,const ClosedPassageCard&,bool check){++starts;strict=check;}
    bool result(DayCloseProof* proof){
        if (strict) *proof={unsigned(csv.size()),10,journalHash("last row\r\n",10)};
        return pass && tailOk;
    }
} passageAudit;
struct Worker:Archive {
 unsigned checks=0,copies=0;bool refuse=false;
 void configure(unsigned,const char*,unsigned){} void invalidate(){}
 bool busy(){return false;} bool pending(){return false;}bool isVerified(const JournalRecord& r){++checks;return Archive::isVerified(r);}
 bool storeVerified(const JournalRecord& r){++copies;return !refuse && Archive::storeVerified(r);}
} archiveWorker;
POLICY_SOURCE
int carImageState(){return -1;}
WORKER_SOURCE
void reopen() {
    assert(journal.open(true));bootThrough=journal.sequence();
    bootOnlyCheckpoint=journal.latest() && journal.oldestRetainedSequence()==bootThrough &&
        journal.latest()->event.kind==3 && !journal.pendingCount();
    guardLoaded=guardBroken=guardDirty=false;clean={};trackedFrom=recoveryCursor=readyToReview=0;
    loadSDGuard();
}
CountRecord next(unsigned n,uint32_t date) { auto r=showCounts(n);r.date=date;r.checksum=countChecksum(r);return r; }
void add(unsigned n,uint32_t date,unsigned kind=1) {JournalEvent e{};e.kind=kind;assert(journal.append(e,next(n,date))==JournalAppend::Durable);}
void drive(unsigned n){for(unsigned i=0;i<n;++i)serviceCleanNight();}
int main(int argc,char** argv){
    assert(argc==2);String mode=argv[1];
    assert(journal.open(true));sdMonitorArmed=true;
    if(mode=="foreign"){nvs={1,2,3};loadSDGuard();assert(guardBroken);drive(20);assert(!flash.eraseBytes);return 0;}
    if(mode=="broken"){nvsOK=false;loadSDGuard();assert(guardBroken);drive(20);assert(!flash.eraseBytes);return 0;}
    if(mode=="mixed" || mode.find("audit-")==0){for(unsigned n=1;n<=6;++n)add(n,20261203);reopen();}
    else loadSDGuard();
    if(mode=="probe-carried" || mode=="probe-new") journal.carryPending(1);
    const unsigned total=mode=="full"?2*journalSlots-1:1700;
    for(unsigned n=mode=="mixed" || mode.find("audit-")==0?7:1;n<=total;++n)add(n,20261203);
    if(mode=="interrupt") {
        reopen();const auto before=flash.bytes;
        drive(9000);assert(clean.incident && readyToReview && flash.bytes==before);
        assert(std::string(clean.reason)=="PREBOOT_PASSAGE_UNCONFIRMED");return 0;
    }
    if(mode=="failure" || mode=="offline"){
        noteStorageIncident("PASSAGE_APPEND_FAILED");
        assert(clean.incident && !nvs.empty() && !strcmp(storageCardHealth("OK"),"PASSAGE_APPEND_FAILED"));
        reopen();assert(clean.incident && !strcmp(storageCardHealth("OK"),"PASSAGE_APPEND_FAILED"));
        const auto before=flash.bytes;
        if(mode=="offline"){sdAvailable=false;drive(100);assert(!archiveWorker.copies);sdAvailable=true;}
        archiveWorker.refuse=true;drive(2);assert(!readyToReview && before==flash.bytes);
        archiveWorker.refuse=false;drive(7000);
        assert(before==flash.bytes && archiveWorker.files.size()==total && readyToReview==total);
        assert(!acknowledgeStorageRecovery("992,1"));
        std::string token="992,"+std::to_string(readyToReview);
        assert(acknowledgeStorageRecovery(token.c_str()) && !clean.incident && before==flash.bytes);
        assert(!acknowledgeStorageRecovery(token.c_str()));
        drive(9000);assert(!clean.incident && journal.availableSlots()==3249);return 0;
    }
    add(total+1,20261204,3);
    csv=std::string(800000,'X')+"last row\r\n";
    observePassageAppend(20261203,csv.size(),"last row\r\n",10);
    if (mode.find("probe-")==0) {
        const char* reason=mode=="probe-car" ? "WRITE_VERIFY_FAIL":"SD_CARD_MISMATCH";
        noteStorageIncident(reason);
        reopen();
        currentTimeMinute=minute=645;
        if(mode=="probe-new"){
            JournalEvent unknown{};unknown.kind=2;unknown.beforeDaily=2;
            assert(journal.append(unknown,CountRecord{})==JournalAppend::Durable);
            reopen();const auto held=flash.bytes;drive(9000);
            assert(journal.pendingBlocksCleanup() && clean.incident && held==flash.bytes && !readyToReview);
            assert(archiveWorker.files.size()==total+2 && archiveWorker.files.at(total+2).event.kind==2);
            assert(!strcmp(archiveHealth,"UNASSIGNED_CHECKPOINT_REQUIRED"));
            add(total+3,20261204,3);
            drive(20);assert(readyToReview==total+3 && !flash.eraseBytes);
            auto stale="992,"+std::to_string(readyToReview);
            add(total+4,20261204,3);
            assert(!acknowledgeStorageRecovery(stale.c_str()));
            drive(20);assert(readyToReview==total+4 && !flash.eraseBytes);
            assert(acknowledgeStorageRecovery(("992,"+std::to_string(readyToReview)).c_str()));
            finishRecoveryBeforeOpening=false;reopen();drive(12000);
            assert(journal.availableSlots()==3249 && !clean.incident);
            reopen();assert(journal.pendingCount()==2 && journal.snapshot()->daily==total+4);
            assert(archiveWorker.files.at(total+2).event.beforeDaily==2);
            return 0;
        }
        passageAudit.pass=mode!="probe-multi";
        const auto original=flash.bytes;
        drive(1);assert(passageAudit.strict && clean.incident);
        if (mode=="probe-race") noteStorageIncident("PASSAGE_APPEND_FAILED");
        drive(9000);
        if(mode=="probe-race"){
            assert(clean.incident && original==flash.bytes && !strcmp(clean.reason,"PASSAGE_APPEND_FAILED"));
            return 0;
        }
        if(mode=="probe-multi"){
            assert(clean.incident && original==flash.bytes && readyToReview==total+1);
            assert(acknowledgeStorageRecovery(("992,"+std::to_string(readyToReview)).c_str()));
            currentTimeMinute=minute=990;drive(50);assert(original==flash.bytes);
            currentTimeMinute=minute=645;drive(12000);
        } else assert(!archiveWorker.copies);
        assert(!clean.incident && journal.availableSlots()==3249 && journal.snapshot()->daily==total+1);
        if(mode=="probe-carried"){
            reopen();assert(journal.pendingCount()==1 && !journal.pendingBlocksCleanup());
            assert(journal.latest()->reserved==1 && journal.snapshot()->daily==total+1);
            journal.carryPending(2);assert(journal.pendingBlocksCleanup());
        }
        return 0;
    }
    if (mode.find("close-")==0) {
        // No saved clean receipt. Exercise the persisted incident after an OTA
        // restart, a morning check and the actual overnight bank release.
        sealCleanJournalDay(20261203,false);drive(1);
        assert(clean.incident && !clean.through && !strcmp(clean.reason,"DAY_CLOSE_UNCONFIRMED"));
        reopen();
        if (mode!="close-night") currentTimeMinute=minute=645;
        const auto original=flash.bytes;
        passageAudit.pass=mode!="close-damaged";
        if (mode=="close-open") {
            currentTimeMinute=minute=1020;drive(8);
            assert(!passageAudit.starts && clean.incident && original==flash.bytes);return 0;
        }
        if (mode=="close-busy") {
            hourlyBusy=true;drive(20);assert(!passageAudit.starts && clean.incident);hourlyBusy=false;
        }
        drive(1);assert(passageAudit.starts==1 && passageAudit.strict && clean.incident);
        if (mode=="close-race") noteStorageIncident("PASSAGE_APPEND_FAILED");
        if (mode=="close-swap") csv.back()='X';
        if (mode=="close-checkpoint") persistOK=false;
        if (mode=="close-nvs") nvsOK=false;
        if (mode=="close-start") currentTimeMinute=minute=1020;
        if (mode=="close-patrol") add(total+2,20261204,3);
        drive(1);
        if (mode=="close-patrol") {
            assert(clean.incident && !flash.eraseBytes);
            drive(2);assert(passageAudit.starts==2 && !clean.incident && clean.through==total+2);return 0;
        }
        assert(original==flash.bytes);
        if (mode=="close-race") {
            reopen();drive(10);assert(passageAudit.starts==1 && clean.incident &&
                !strcmp(clean.reason,"PASSAGE_APPEND_FAILED"));return 0;
        }
        if (mode=="close-nvs" || mode=="close-damaged" || mode=="close-swap" ||
            mode=="close-checkpoint" || mode=="close-start") {
            assert(clean.incident && !clean.through && !flash.eraseBytes);return 0;
        }
        assert(!clean.incident && clean.valid() && clean.first==1 && clean.through==total+1 &&
               clean.tailLength==10 && trackedFrom==1 && !readyToReview);
        reopen();assert(clean.valid() && !clean.incident && clean.first==1);
        if (mode=="close-next") {
            // Today's traffic extends the receipt. No second false warning
            // when the two consecutive shows share the same flash bank.
            for (unsigned n=1;n<=100;++n) add(total+1+n,20261204);
            drive(10);assert(!flash.eraseBytes);
            add(total+102,20261205,3);
            sealCleanJournalDay(20261204,true);
        }
        currentTimeMinute=minute=1;
        drive(9000);assert(!clean.incident && journal.availableSlots()==3249 &&
            !archiveWorker.copies && journal.snapshot()->date==(mode=="close-next"?20261205U:20261204U));
        return 0;
    }
    sealCleanJournalDay(20261203, mode!="missed-close");
    assert(!opens); // The rollover hook only captured RAM.
    tailOk=mode!="bad-tail";
    drive(1);
    if (mode=="bad-tail"){assert(clean.incident && !flash.eraseBytes);return 0;}
    if(mode=="missed-close"){const auto before=flash.bytes;assert(clean.incident);drive(100);assert(before==flash.bytes);return 0;}
    assert(clean.through==total+1);
    if(mode.find("audit-")==0){
        const auto original=flash.bytes;
        passageAudit.pass=mode!="audit-damaged";
        if(mode!="audit-overnight"){
            noteStorageIncident("PREBOOT_PASSAGE_UNCONFIRMED");reopen();
            currentTimeMinute=minute=540;
        }
        drive(1);assert(passageAudit.starts==1);
        if(mode=="audit-race") noteStorageIncident("SUMMARY_WRITE_FAILED");
        if(mode=="audit-swap") tailOk=false;
        drive(1);
        if(mode=="audit-race"){assert(!strcmp(clean.reason,"SUMMARY_WRITE_FAILED") && clean.incident);return 0;}
        if(mode=="audit-damaged" || mode=="audit-swap"){assert(clean.incident && clean.first==7 && flash.bytes==original);return 0;}
        assert(!clean.incident && clean.first==1 && clean.through==total+1 && flash.bytes==original);
        reopen();assert(!clean.incident && clean.first==1);currentTimeMinute=minute=1;
        drive(9000);assert(journal.availableSlots()==3249 && !archiveWorker.copies);return 0;
    }
    if(mode=="patrol" || mode=="patrol-power" || mode=="protected" || mode=="six-am"){
        auto patrol=next(total+2,20261204);
        patrol.show=4420;patrol.daily=1;memset(patrol.official,0,sizeof(patrol.official));
        memset(patrol.hourly,0,sizeof(patrol.hourly));patrol.hourly[0]=1;
        patrol.checksum=countChecksum(patrol);
        JournalEvent event{};event.kind=mode=="protected"?1:3;
        assert(journal.append(event,patrol)==JournalAppend::Durable);
        ++patrol.sequence;++patrol.daily;++patrol.hourly[0];patrol.checksum=countChecksum(patrol);
        assert(journal.append(event,patrol)==JournalAppend::Durable);
        if(mode=="six-am"){
            currentTimeMinute=minute=360;const auto before=flash.bytes;
            drive(1000);assert(flash.bytes==before && !archiveWorker.copies);
            currentTimeMinute=minute=359;
        }
        if(mode=="patrol-power")reopen();
        drive(1000);
        if(mode=="protected"){assert(journal.sequence()==total+3 && !clean.covers(total+2));return 0;}
        assert(!archiveWorker.copies && !archiveWorker.checks && !clean.incident);
        assert(journal.availableSlots()==3249 && journal.open(true));
        assert(!memcmp(journal.snapshot(),&patrol,sizeof(patrol)));return 0;
    }
    if(mode=="mixed"){drive(9000);assert(clean.incident && readyToReview);assert(!flash.eraseBytes);return 0;}
    if(mode=="power"){reopen();assert(clean.through==total+1);}
    if(mode=="card-swap"){reopen();tailOk=false;drive(8);assert(clean.incident && !flash.eraseBytes);return 0;}
    currentTimeMinute=minute=900;const auto before=flash.bytes;
    drive(80);assert(before==flash.bytes && !archiveWorker.copies);
    currentTimeMinute=minute=1;
    if(mode=="power"){
        drive(5); // committed bank receipt and first sectors
        reopen();assert(clean.through==total+1);
    }
    drive(6500);
    assert(!archiveWorker.copies && !archiveWorker.checks && opens>=1 && opens<=4);
    assert(journal.availableSlots()==3249 && journal.sequence()==total+2);
    const auto expected=next(total+1,20261204);
    assert(journal.open(true) && journal.snapshot() && !memcmp(&expected,journal.snapshot(),sizeof(expected)));
    add(total+2,20261204);
    drive(6500);assert(journal.availableSlots()==3248 && !archiveWorker.copies);
}
