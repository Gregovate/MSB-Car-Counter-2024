// One fresh process per scenario. Use the real count service, scheduler, CSV
// writers, flash store and clean-close guard with RAM-backed SD, NVS and RTC.
#define TEST_SD_GUARD
#define TEST_HOURLY_BUSY
#define TEST_CLOSING_CHECKPOINT
bool hourlyBusy=false;
bool hourlyCsvBusy(){return hourlyBusy;}
#define TRAFFIC_OPERATING_TEST
#define main count_recovery_scenarios
#include "count_recovery_test.cpp"
#undef main
#include "../src/services/OperatingSettings.cpp"
#include "../src/services/EnvironmentService.cpp"
#include "../src/services/ShowSummary.cpp"
#include "traffic/CleanNightReceipt.h"

auto& journal=nativeJournal;
struct {uint32_t floor=1, date=20261127;} session;
struct {bool isVerified(const traffic::JournalRecord&){return false;}} archiveWorker;
struct {bool getBool(const char*,bool fallback){return fallback;} void remove(const char*){}} sessionPrefs;
uint32_t bootId=42;
uint32_t esp_random(){return 55;}
const char* root(){return String(THIS_MQTT_CLIENT)=="espGateCounter" ? "GC":"CC";}
JOURNAL_SOURCE

// Assemble the real device callback. Calendar validation has its own suite.
// Exercise the path on which it accepts a changed value, including Gate's anchor.
using byte=uint8_t;
bool handlePassageDebugCommand(const char*,const char*){return false;}
bool acknowledgeStorageRecovery(const char*){assert(false);return false;}
bool acceptedDays=false,acceptedAnchor=false;
bool acceptDaysRunning(const char*){acceptedDays=true;return true;}
bool applyDaysAnchor(uint32_t,uint32_t){acceptedAnchor=true;return true;}
void acceptShowStartDate(const String&){}
const char* MQTT_SUB_CC_SHOW_START_DATE="start";
const char* MQTT_SUB_CC_ENTER_TOTAL="enter";
const char* MQTT_SUB_LOGGING="logging";
bool loggingEnabled=false;
uint32_t entranceDay=0,entranceStamp=0;
bool topicIs(const char* a,const char* b){return !strcmp(a,b);}
bool parseCountCorrection(const char*,uint32_t&){return false;}
MQTT_SOURCE
void deliver(std::string topic,std::string message) {
    callback(topic.data(),reinterpret_cast<byte*>(message.data()),message.size());
}

void restartCounter() {
    reboot();
    assert(journal.open(true));
    bootThrough=journal.sequence();
    guardLoaded=guardBroken=guardDirty=closingComplete=false;
    closingThrough=trackedFrom=0;
    clean={};lastPassage={};closingPassage={};
    loadSDGuard();
    assert(restoreCountState());
    initializeOperatingSettings();
    assert(!completedShowSummaryDate);
}

int main(int argc,char** argv) {
    assert(argc==3);
    const bool gate=std::string(argv[1])=="Gate";
    const std::string mode=argv[2];
    legacy();
    THIS_MQTT_CLIENT=gate ? "espGateCounter":"espCarCounter";
    seasonFolder=gate ? "/GC/2026":"/CC/2026";
    const std::string folder=seasonFolder+"/";
    rtc.current=DateTime(2026,12,11,4);
    nativeJournalEnabled=true;
    assert(journal.open(true));
    noteFreshCountFolder();
    assert(restoreCountState());
    nativeProduction=true;
    beginSDMonitoring();
    initializeOperatingSettings();
    const char* topic="msb/traffic/TestCounter/Config/operatingSettings";
    auto send=[&](int date,int extension=0,int alarm=60000) {
        auto command=settings;
        command.issuedDate=date;command.extension=extension;command.alarmMs=alarm;
        const bool replayAfterBoot=settingsHealth=="OK_RESTORED" && settingsText(command)==settingsText(settings);
        deliver(topic,settingsText(command));
        assert(settingsHealth==(replayAfterBoot ? "OK_RESTORED":"OK"));
    };
    send(20261211);
    rtc.current=DateTime(2026,12,11,17,15);
    serviceShowSchedule();
    // Synthetic Dec 11 totals exercise the reported five buckets and season carry.
    const unsigned buckets[]={197,260,277,156,6};
    for(int i=0;i<5;++i) hourlyCount[17+i]=officialHourly[17+i]=buckets[i];
    totalDailyCars=896;totalShowCars=9384;
    assert(persistCountState());
    if(mode!="hourly-missing") reportHourlyExportStatus("OK");
    if(mode=="same-day" || mode=="retry") {
        rtc.current=DateTime(2026,12,11,20,55);
        send(20261211,15);
        assert(effectiveExtension()==15);
    }
    rtc.current=DateTime(2026,12,11,22);
    if(mode=="failed-first") failWrite=folder+"ShowSummary.csv.pending";
    if(mode=="failed-summary") failWrite=folder+"ShowSummaryBuckets.csv.pending";
    // A mismatched flash snapshot makes the actual closing checkpoint fail.
    if(mode=="failed-close") ++totalDailyCars;
    ticks+=10001;
    serviceShowSchedule();
    failWrite.clear();
    if(mode=="failed-close") --totalDailyCars;
    const std::string reports=folder+"ShowSummaryBuckets.csv";
    if(mode!="failed-summary") {
        assert(disk.at(reports).find("2026-12-11,0,197,260,277,156,6,896,9384,")!=std::string::npos);
        if(mode!="failed-close" && mode!="failed-first") assert(journal.latest()->event.kind==8);
    }
    if(mode=="same-day" || mode=="retry") {
        // An accepted same-day change must still require another verified export.
        assert(disk.at(reports).find(",15\n")!=std::string::npos);
        send(20261211,15,61000);
        assert(!completedShowSummaryDate);
        if(mode=="retry") {
            const auto seq=journal.sequence();
            ticks+=10001;serviceShowSchedule();
            assert(completedShowSummaryDate==20261211 && journal.sequence()==seq);
            assert(disk.at(reports).find(",15\n")!=std::string::npos);
        }
    }
    // A nonzero receipt from a different date must never authorize cleanup.
    if(mode=="stale-proof") completedShowSummaryDate=20261210;
    if(mode=="incomplete-counts") officialCountsComplete=false;
    if(mode=="pending") recordPendingVehicle();
    if(mode=="existing-hold") {
        noteStorageIncident("DAY_CLOSE_UNCONFIRMED");
        // Consecutive appends must advance the CSV tail even across file opens.
        // A real length mismatch must supersede an old, auditable uncertainty.
        const String path=folder+(gate?"ExitLog.csv":"EnterLog.csv");
        auto append=[&]{
            auto log=recordingOpen(path,FILE_APPEND);
            assert(log && log.print("row\r\n")==5);
            observePassageAppend(20261211,log.position(),"row\r\n",5);
            log.close();
        };
        append();append();
        assert(lastPassage.end==10 && !strcmp(clean.reason,"DAY_CLOSE_UNCONFIRMED"));
    }
    if(mode=="hourly-busy") hourlyBusy=true;
    if(mode=="failed-hourly") reportHourlyExportStatus("WRITE_VERIFY_FAILED");
    if(mode=="early") {
        rtc.current=DateTime(2026,12,11,23,59,59);
        send(20261212);
        assert(settings.issuedDate==20261211);
    }
    const auto priorIncident=clean.incident;
    const auto before=disk[reports];
    rtc.current=DateTime(2026,12,12,0,0,2);
    ticks+=3000;
    if(mode=="reboot") {
        // A restart without a sealed interval restores counts but cannot certify it.
        restartCounter();
        send(20261212);
    } else if(mode=="early") serviceShowSchedule();
    else if(mode=="counts-first") {serviceCountState();send(20261212);}
    else if(mode=="calendar") {
        deliver("msb/traffic/TestCounter/Config/resetDaysRunning","15");
        assert(acceptedDays && completedShowSummaryDate==20261211);
        deliver("msb/traffic/CarCounter/Calendar/daysRunningAnchor","20261127,983055");
        assert(acceptedAnchor==HAS_ANCHOR && completedShowSummaryDate==20261211);
        send(20261212);
    } else {
        if(mode=="wrong-date") {
            const auto unchanged=disk;
            assert(!writeOfficialSummaries() && disk==unchanged);
            assert(completedShowSummaryDate==20261211);
        }
        send(20261212);
        if(mode=="retained") {send(20261212);send(20261212,0,61000);}
    }
    serviceCountState();
    assert(settings.issuedDate==20261212 && totalDailyCars==0 && totalShowCars==9384);
    assert(disk[reports]==before && officialDailyPassages()==0);
    assert(verifyCurrentSDCheckpoint());
    traffic::CountRecord closed{};
    const auto& bytes=disk.at(folder+"ClosedCounts-20261211.bin");
    assert(bytes.size()==sizeof(closed));
    memcpy(&closed,bytes.data(),sizeof(closed));
    assert(traffic::validCountRecord(closed) && closed.date==20261211 && closed.daily==896 && closed.show==9384);
    for(int i=0;i<5;++i) assert(closed.official[17+i]==buckets[i]);
    assert(!completedShowSummaryDate);
    if(mode=="interrupted") restartCounter();
    if(mode=="corrupt-checkpoint") disk[folder+(countSlot ? "CountState.b":"CountState.a")].clear();
    verifyCleanClose();
    if(priorIncident) assert(clean.incident==priorIncident);
    assert(!rawVerifiedThrough); // No recovery or acknowledgment was used.
    if(mode=="reboot" || mode=="interrupted") {
        assert(!clean.covers(bootThrough) && !clean.through);
        assert(totalDailyCars==0 && totalShowCars==9384 && verifyCurrentSDCheckpoint());
    } else if(mode=="counts-first" || mode=="settings-first" || mode=="early" || mode=="retained" ||
              mode=="calendar" || mode=="retry" || mode=="wrong-date" || mode=="sealed-reboot") {
        assert(!clean.incident && clean.valid() && clean.covers(journal.sequence()));
        const auto through=clean.through;
        if(mode=="sealed-reboot") {
            restartCounter();
            assert(clean.valid() && clean.covers(through));
        }
        send(20261212);serviceCountState();verifyCleanClose();
        assert(clean.through==through && !clean.incident);
    } else {
        assert(clean.incident && !clean.through);
        const char* reason=(mode=="failed-first" || mode=="failed-summary") ? "SUMMARY_WRITE_FAILED":
            mode=="failed-hourly" ? "HOURLY_EXPORT_FAILED":"DAY_CLOSE_UNCONFIRMED";
        assert(!strcmp(clean.reason,reason));
        if(mode=="existing-hold") {
            observePassageAppend(20261212,15,"row\r\n",5);
            observePassageAppend(20261212,25,"row\r\n",5); // Simulated gap in the file.
            assert(clean.incident!=priorIncident && !strcmp(clean.reason,"PASSAGE_LOG_LENGTH_CHANGED"));
        }
    }
}
