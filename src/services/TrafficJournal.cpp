#include "traffic/Firmware.h"
#include "traffic/Esp32JournalPartition.h"
#include "traffic/DeferredJournalArchive.h"
#include "traffic/DeferredClosedPassageAudit.h"
#include <esp_system.h>
#include "traffic/CleanNightReceipt.h"
#include "traffic/OccupancyPage.h"
#include <Preferences.h>

int carImageState(); // JournalInspection.cpp owns the block buffers.
bool carImageBusy();
namespace {
traffic::Esp32JournalPartition partition;
traffic::JournalStore<traffic::Esp32JournalPartition> journal(partition);
bool initialized=false,opened=false,durable=false;
traffic::DeferredJournalArchive<fs::SDFS> archiveWorker(SD);
traffic::DeferredClosedPassageAudit<traffic::Esp32JournalPartition,fs::SDFS> passageAudit(partition,SD);
uint32_t archivedThrough=0,lastArchiveMs=0,bootId=0;
traffic::JournalEvent vehicle{};
bool vehiclePending=false;
Preferences sessionPrefs;
enum SessionPhase : uint32_t { Test, Requested, Archived, Ready };
struct SessionReceipt { uint32_t phase, floor, date, checksum; };
SessionReceipt session{};
bool sessionFault=false;
bool rejectedSessionCard=false;
const char* sessionStatus="TEST";

const char* health="NOT_INITIALIZED";
const char* archiveHealth="NOT_ATTEMPTED";
const char* root(){return String(THIS_MQTT_CLIENT)=="espGateCounter" ? "GC":"CC";}
const char* storeHealth() {
    switch(journal.health()) {
    case traffic::JournalHealth::Ready:return "OK";
    case traffic::JournalHealth::ForeignData:return "FOREIGN_DATA_PRESERVED";
    case traffic::JournalHealth::LayoutRejected:return "LAYOUT_REJECTED_OTA_PRESERVED";
    case traffic::JournalHealth::Full:return "FULL_SD_ARCHIVE_REQUIRED";
    case traffic::JournalHealth::Corrupt:return "CORRUPT_PRESERVED";
    case traffic::JournalHealth::ReadFailed:return "FLASH_READ_FAILED";
    case traffic::JournalHealth::WriteFailed:return "FLASH_WRITE_FAILED";
    default:return "NOT_READY";
    }
}
}
namespace {
traffic::CleanNightReceipt clean;
uint32_t bootThrough=0, trackedFrom=0, recoveryCursor=0, readyToReview=0, rawVerifiedThrough=0;
bool bootOnlyCheckpoint=false, guardLoaded=false, guardBroken=false, guardDirty=false;
bool sdMonitorArmed=false;
// Only these two periodic probes can recover automatically, and only if
// the independent full-show audit proves every passage and the close.
bool probeHold() {
    return clean.incident && (!strcmp(clean.reason,"WRITE_VERIFY_FAIL") ||
                              !strcmp(clean.reason,"SD_CARD_MISMATCH"));
}
bool finishRecoveryBeforeOpening=false;
uint32_t probeGeneration=0;
struct PassageTail {
    uint32_t date=0, end=0;
    size_t length=0;
    char row[128]{};
};
PassageTail lastPassage, closingPassage;
uint32_t closingThrough=0;
bool closingComplete=false;
uint32_t checkedBankGeneration[2]{};
Preferences sdGuardPrefs;

bool saveSDGuard() {
    clean.checksum=traffic::journalHash(&clean,offsetof(traffic::CleanNightReceipt,checksum));
    traffic::CleanNightReceipt readback{};
    guardBroken=sdGuardPrefs.putBytes("state",&clean,sizeof(clean))!=sizeof(clean) ||
        sdGuardPrefs.getBytes("state",&readback,sizeof(readback))!=sizeof(readback) ||
        memcmp(&readback,&clean,sizeof(clean))!=0;
    return !guardBroken;
}

void loadSDGuard() {
    if (guardLoaded || !productionActive()) return;
    guardLoaded=true;
    guardBroken=!sdGuardPrefs.begin("traffic-sdguard",false);
    if (guardBroken) return;
    if (sdGuardPrefs.isKey("state")) {
        traffic::CleanNightReceipt saved{};
        if (sdGuardPrefs.getBytes("state",&saved,sizeof(saved))!=sizeof(saved) || !saved.valid()) {
            guardBroken=true;return;
        }
        if (saved.floor==session.floor && saved.sessionDate==session.date) clean=saved;
    }
    clean.floor=session.floor;clean.sessionDate=session.date;
    if (clean.through>journal.sequence() || clean.reviewedThrough>journal.sequence()) {guardBroken=true;return;}
    // Resume an interrupted, explicitly reviewed interval only at its
    // exact saved endpoint. A later undated passage needs its own evidence.
    if (!clean.incident && clean.reviewedThrough && clean.reviewedThrough==journal.sequence()) {
        journal.retainReviewedBalance(clean.reviewedThrough);
        finishRecoveryBeforeOpening=true;
    }
    trackedFrom=clean.covers(bootThrough) ? clean.first :
        (bootOnlyCheckpoint && bootThrough ? bootThrough : bootThrough+1);
}

struct BankReleaseProof {
    bool isVerified(const traffic::JournalRecord& r) {
        return clean.covers(r.sequence) || archiveWorker.isVerified(r);
    }
};
}

void beginSDMonitoring() {sdMonitorArmed=true;loadSDGuard();}

void observePassageAppend(uint32_t date,uint32_t end,const char* row,size_t length) {
    // Keep one witness in RAM. No per-passage SD reopen or flash acknowledgement.
    if (!length || length>sizeof(lastPassage.row) || end<length ||
        (lastPassage.date==date && end-length!=lastPassage.end)) {
        noteStorageIncident("PASSAGE_LOG_LENGTH_CHANGED");return;
    }
    lastPassage.date=date;lastPassage.end=end;lastPassage.length=length;
    memcpy(lastPassage.row,row,length);
}

void noteStorageIncident(const char* reason) {
    if (!sdMonitorArmed || !productionActive()) return;
    loadSDGuard();
    finishRecoveryBeforeOpening=false;
    ++probeGeneration;
    const uint32_t through=journal.sequence();
    // Neither auditable uncertainty may mask a subsequent actual storage fault.
    // A different incident also invalidates an in-flight read-only audit.
    const bool definiteFault=(!strcmp(clean.reason,"PREBOOT_PASSAGE_UNCONFIRMED") ||
        !strcmp(clean.reason,"DAY_CLOSE_UNCONFIRMED")) && strcmp(reason,clean.reason);
    // Never let a probe hide a later failed passage write or a card swap.
    if (!clean.incident || readyToReview || definiteFault || (probeHold() && strcmp(clean.reason,reason))) {
        recoveryCursor=0; // Reverify suspect data independently of any clean cursor.
        const uint32_t previous=clean.incident;
        clean.incident=esp_random();
        if (clean.incident==previous) ++clean.incident;
        if (!clean.incident) clean.incident=1;
        snprintf(clean.reason,sizeof(clean.reason),"%s",reason);
        clean.affectedThrough=through;
        // Persist the first fault even when MQTT is offline. Future faults in
        // the same incident invalidate any operator acknowledgement in RAM.
        if (!guardBroken) saveSDGuard();
        publishMQTT((String(topic_base_path)+"/System/sd/health").c_str(),storageCardHealth(reason),true);
    }
    if (through>clean.affectedThrough) {clean.affectedThrough=through;guardDirty=true;}
    readyToReview=0;checkedBankGeneration[0]=checkedBankGeneration[1]=0;
}

const char* storageCardHealth(const char* probe) {
    if (guardBroken) return "SD_RECOVERY_STATE_UNAVAILABLE";
    return clean.incident ? clean.reason : probe;
}

void sealCleanJournalDay(uint32_t date,bool outputsComplete) {
    // Rollover can be called while accepting a crossing. Freeze only RAM
    // here; the overnight service performs the tail read and persists proof.
    const auto* snapshot=journal.snapshot();
    if (!snapshot || !productionActive()) return;
    closingComplete=outputsComplete && sdAvailable && date<snapshot->date && !journal.pendingBlocksCleanup();
    closingThrough=journal.sequence();
    closingPassage=(lastPassage.date==date)?lastPassage:PassageTail{};
    lastPassage={};

}

namespace {
bool cardHasPassageTail(uint32_t end,size_t length,uint32_t digest) {
    if (!length) return true;
    const String path=String(seasonFolder)+(strcmp(root(),"CC")?"/ExitLog.csv":"/EnterLog.csv");
    File f=recordingOpen(path,FILE_READ);
    uint8_t actual[128];
    const bool ok=length<=sizeof(actual) && end>=length && f && f.size()>=end &&
        f.seek(end-length) && f.read(actual,length)==length && traffic::journalHash(actual,length)==digest;
    f.close();return ok;
}
void verifyCleanClose() {
    const uint32_t through=closingThrough;
    closingThrough=0;
    if (clean.incident || guardBroken || !through || !trackedFrom || through<trackedFrom) return;
    if (!closingComplete || !verifyCurrentSDCheckpoint()) {noteStorageIncident("DAY_CLOSE_UNCONFIRMED");return;}
    if (closingPassage.length) {
        const uint32_t digest=traffic::journalHash(closingPassage.row,closingPassage.length);
        if (!cardHasPassageTail(closingPassage.end,closingPassage.length,digest)) {
            noteStorageIncident("PASSAGE_TAIL_VERIFY_FAILED");return;
        }
        clean.tailEnd=closingPassage.end;clean.tailLength=closingPassage.length;clean.tailHash=digest;
    }
    clean.first=trackedFrom;clean.through=through;
    saveSDGuard();
}
}

bool acknowledgeStorageRecovery(const char* token) {
    loadSDGuard();
    if (!guardLoaded || guardBroken || !clean.incident || !readyToReview || !sdAvailable ||
        !countsReady() || !opened || !productionActive() ||
        !journal.pendingCheckpointReady() || readyToReview!=journal.sequence() || readyToReview<clean.affectedThrough) return false;
    char expected[40];snprintf(expected,sizeof(expected),"%lu,%lu",
        (unsigned long)clean.incident,(unsigned long)readyToReview);
    if (strcmp(expected,token) || !productionCardMatches() || !verifyCurrentSDCheckpoint()) return false;
    const uint32_t confirmed=readyToReview;
    // All affected records now have independently verified recovery files.
    // Start a fresh clean interval; mixed/older banks still verify their raw
    // recovery records before release. No counts or files change on this command.
    clean.incident=0;clean.reason[0]=0;clean.affectedThrough=0;
    clean.reviewedThrough=confirmed;
    clean.tailEnd=clean.tailLength=clean.tailHash=0;
    clean.first=clean.through=0;bootThrough=journal.sequence();trackedFrom=bootThrough+1;
    readyToReview=recoveryCursor=0;guardDirty=false;
    if (!saveSDGuard()) return false;
    journal.retainReviewedBalance(confirmed);
    finishRecoveryBeforeOpening=true;
    publishMQTT((String(topic_base_path)+"/System/sd/health").c_str(),"OK",true);
    return true;
}

void initializeTrafficJournal() {
    if(initialized)return;
    initialized=true;bootId=esp_random();
    opened=journal.open(partition.begin());health=storeHealth();durable=opened && journal.snapshot();
    bootThrough=journal.sequence();
    bootOnlyCheckpoint=opened && journal.latest() && journal.oldestRetainedSequence()==bootThrough &&
        journal.latest()->event.kind==3 && journal.snapshot() && !journal.pendingBlocksCleanup();
    // No automatic formatting/mounting; unknown existing contents survive.
    Serial.printf("Traffic journal: %s; slots=%lu\n",health,(unsigned long)journal.availableSlots());
}
const traffic::CountRecord* latestTrafficSnapshot(){initializeTrafficJournal();return opened?journal.snapshot():nullptr;}
uint32_t journalPendingVehicles(){initializeTrafficJournal();return opened?journal.pendingCount():0;}
const char* trafficJournalHealth(){return health;}
bool trafficJournalDurable(){return durable;}
void setTrafficVehicleEvent(uint32_t endMs,uint32_t passageMs,uint32_t followMs,uint32_t brokenMs,uint32_t betweenMs,uint32_t clearBeforeMs) {
    vehicle={};vehicle.bootId=bootId;vehicle.kind=1;vehicle.direction=1;
    vehicle.endUptimeMs=endMs;vehicle.passageMs=passageMs;vehicle.followMs=followMs;
    vehicle.bBrokenMs=brokenMs;vehicle.betweenMs=betweenMs;vehicle.clearBeforeMs=clearBeforeMs;
    vehicle.maxSampleGapMs=beamCaptureMaxGapMs();
    vehicle.flags=beamCaptureDropped()?1:0;
    vehicle.beforeDaily=totalDailyCars;vehicle.beforeShow=totalShowCars;
    vehiclePending=false; // Maintenance/reset snapshots must not consume this staged event.
}
bool appendTrafficSnapshot(const traffic::CountRecord& counts) {
    initializeTrafficJournal();
    traffic::JournalEvent e=vehiclePending?vehicle:traffic::JournalEvent{};
    e.bootId=bootId;e.localEpoch=countEventTime().unixtime();
    if(!vehiclePending){e.kind=3;e.endUptimeMs=millis();}
    const auto result=journal.append(e,counts);
    vehiclePending=false;durable=result==traffic::JournalAppend::Durable;health=storeHealth();
    return durable;
}
bool appendUndatedTraffic(uint32_t pending) {
    initializeTrafficJournal();
    traffic::JournalEvent e=vehiclePending?vehicle:traffic::JournalEvent{};
    e.bootId=bootId;e.kind=2;e.localEpoch=countEventClockValid()?countEventTime().unixtime():0;e.beforeDaily=pending;
    // No date or fictitious baseline. Pending aggregate is in this committed event.
    traffic::CountRecord empty{};
    const auto result=journal.append(e,empty);
    vehiclePending=false;durable=result==traffic::JournalAppend::Durable;health=storeHealth();
    return durable;
}
bool journalArchiveBusy() { return carImageBusy() || archiveWorker.busy() || passageAudit.busy(); }
void publishTrafficJournalHealth() {
    const String base=String(topic_base_path)+"/System/";
    publishMQTT((base+"journalHealth").c_str(),health,true);
    publishMQTT((base+"journalArchive").c_str(),archiveHealth,true);
    publishMQTT((base+"journalFreeRecords").c_str(),String(opened?journal.availableSlots():0),true);
    publishMQTT((base+"productionSession").c_str(),sessionStatus,true);
    if (guardBroken || clean.incident)
        publishMQTT((base+"sd/health").c_str(),storageCardHealth("OK"),true);
    char token[40]="";
    if (clean.incident && readyToReview) snprintf(token,sizeof(token),"%lu,%lu",
        (unsigned long)clean.incident,(unsigned long)readyToReview);
    publishMQTT((base+"sdRecoveryAcknowledgement").c_str(),token,true);
    publishBeamCaptureHealth();
}
// A patrol outside the show writes a dated count checkpoint. If it landed in
// the same bank as yesterday, its complete state can move to the surviving
// checkpoint. Inspect one flash record per idle pass and verify SD before release.
bool verifyMixedPatrolBank(uint32_t date) {
    static uint32_t start=0, cursor=0;
    static bool blocked=false;
    const unsigned newest=journal.bankLastSequence(1)>journal.bankLastSequence(0) ? 1U : 0U;
    if (clean.incident || journal.sequence()<=clean.through ||
        !clean.covers(journal.bankFirstSequence(newest))) return false;
    if (start!=clean.through) {start=cursor=clean.through;blocked=false;}
    if (blocked) return false;
    if (cursor<journal.sequence()) {
        traffic::JournalRecord next{};
        if (!journal.readRecentRecord(cursor+1,next) || next.event.kind!=3 ||
            next.reserved!=journal.pendingCount() || next.counts.date!=date || !next.counts.officialComplete) blocked=true;
        for (auto n:next.counts.official) if (n) blocked=true;
        if (blocked) return false; // New official or unassigned events need their own close.
        cursor=next.sequence;return true;
    }
    if (!productionCardMatches() || journal.pendingBlocksCleanup() || !persistCountState() ||
        !verifyCurrentSDCheckpoint()) {
        noteStorageIncident("SD_RELEASE_PROOF_FAILED");return true;
    }
    if (clean.incident || cursor!=journal.sequence()) return true;
    clean.through=cursor;
    saveSDGuard();
    return true;
}

// A clean receipt can cover only the interval after a reboot. Extend it
// backwards after verifying the missing history. If the close itself was
// unconfirmed, rebuild the receipt only from the complete, stricter audit.
bool servicePrebootPassageAudit() {
    static bool running=false;
    static uint32_t startedSnapshot=0, lastAttemptMs=0, startedGeneration=0;
    static uint32_t attemptedFirst=0, attemptedThrough=0, attemptedIncident=0, attemptedSeal=0;
    const uint32_t first=journal.oldestRetainedSequence();
    const bool probe=probeHold();
    const bool dayClose=probe || (clean.incident && !strcmp(clean.reason,"DAY_CLOSE_UNCONFIRMED"));
    // A missed close has no trusted suffix. Audit the entire retained interval
    // through today's live checkpoint, including any off-hours patrol records.
    const uint32_t through=dayClose ? journal.sequence() :
        (clean.affectedThrough>clean.through ? clean.affectedThrough : clean.through);
    const bool prebootOnly=clean.incident && !strcmp(clean.reason,"PREBOOT_PASSAGE_UNCONFIRMED");
    const bool eligible=opened && sdAvailable && countsReady() && guardLoaded && !guardBroken &&
        !closingThrough && !journal.retiring() && !journal.pendingBlocksCleanup() && first>=session.floor &&
        (dayClose ? (first && clean.affectedThrough>=first && clean.affectedThrough<=through &&
                     journal.health()==traffic::JournalHealth::Ready) :
                    (clean.first>first && clean.through && (!clean.incident || prebootOnly)));
    if (running) {
        if (passageAudit.busy()) return true;
        running=false;
        traffic::DayCloseProof tail{};
        const bool passed=passageAudit.result(&tail);
        // A passage during the check can advance the live checkpoint. Retry
        // using the new state before accepting this result.
        if (!journal.snapshot() || journal.snapshot()->sequence!=startedSnapshot) {
            attemptedFirst=0;return true;
        }
        if (!passed || startedGeneration!=probeGeneration || !eligible || first!=attemptedFirst || through!=attemptedThrough ||
            clean.incident!=attemptedIncident || clean.first!=attemptedSeal) return false;
        if (dayClose) {
            // Recheck the active card after the asynchronous scan. A changed
            // checkpoint, a swapped card or a new fault cannot clear the hold.
            if (!rtcReady || rtc.lostPower() || officialShowNow() || !tail.length ||
                !productionCardMatches() || !verifyCurrentSDCheckpoint() ||
                !cardHasPassageTail(tail.end,tail.length,tail.hash)) return false;
            const auto now=rtc.now();
            if (!now.isValid() || now.hour()*60+now.minute()>=showStartMin ||
                now.year()*10000UL+now.month()*100UL+now.day()!=journal.snapshot()->date) return false;
        }
        const auto previous=clean;
        if (dayClose) {
            clean.tailEnd=tail.end;clean.tailLength=tail.length;clean.tailHash=tail.hash;
        }
        clean.first=first;clean.through=through;
        clean.incident=clean.affectedThrough=0;clean.reason[0]=0;
        if (saveSDGuard()) {
            finishRecoveryBeforeOpening=probe;
            if (trackedFrom==previous.first || bootThrough<=through) trackedFrom=first;
            recoveryCursor=readyToReview=0;guardDirty=false;
            checkedBankGeneration[0]=checkedBankGeneration[1]=0;
            archiveHealth="IDLE";
            publishMQTT((String(topic_base_path)+"/System/sd/health").c_str(),"OK",true);
            publishTrafficJournalHealth();
        } else {
            clean=previous; // A failed receipt write must not report a successful clearance.
            archiveHealth="SD_RECOVERY_STATE_UNAVAILABLE";
        }
        return true;
    }
    if (!eligible || (!prebootOnly && !dayClose && currentTimeMinute>=360) ||
        (attemptedFirst==first && attemptedThrough==through && attemptedIncident==clean.incident &&
         attemptedSeal==clean.first && millis()-lastAttemptMs<3600000UL)) return false;
    // A previously reported hold may be checked after a morning firmware update.
    // A successful audit permits bounded catch-up before the opening cutoff.
    if (currentTimeMinute>=360 && currentTimeMinute>=unsigned(showStartMin)) return false;
    if (dayClose && hourlyCsvBusy()) return false;
    if (archiveWorker.busy()) return true;
    attemptedFirst=first;attemptedThrough=through;attemptedIncident=clean.incident;attemptedSeal=clean.first;
    lastAttemptMs=millis();
    if (!rtcReady || rtc.lostPower()) return false;
    const auto now=rtc.now();
    if (!now.isValid() || now.year()!=recordingYear() || officialShowNow() ||
        !journal.snapshot()) return false;
    const uint32_t today=now.year()*10000UL+now.month()*100UL+now.day();
    if (journal.snapshot()->date!=today || (dayClose && now.hour()*60+now.minute()>=showStartMin)) return false;
    traffic::ClosedPassageRange job={{journal.bankFirstSequence(0),journal.bankFirstSequence(1)},
        {journal.bankLastSequence(0),journal.bankLastSequence(1)}, first, through, today,
        session.floor,static_cast<unsigned>(recordingYear()),root()};
    const traffic::ClosedPassageCard witnesses={session.date,clean.tailEnd,clean.tailLength,clean.tailHash,*journal.snapshot()};
    startedGeneration=probeGeneration;
    startedSnapshot=witnesses.current.sequence;
    archiveHealth="CHECKING_PREBOOT_HISTORY";
    passageAudit.start(job,witnesses,dayClose);running=true;
    return true;
}

// GAL 2026-12-18. This field build is limited to the operator-selected
// Car incident. A verified complete image replaces per-record files for
// this interval only. It does not certify CSV completeness or change counts.
bool serviceCarImage() {
    static uint32_t endpoint=0, generation=0;
    if (clean.incident!=1709680824U || strcmp(clean.reason,"WRITE_VERIFY_FAIL") ||
        strcmp(root(),"CC") || session.floor!=15 || session.date!=20261127 ||
        clean.through!=12144 || !opened || !guardLoaded || guardBroken ||
        !countsReady() || !sdAvailable || !rtcReady || closingThrough ||
        journal.retiring() || journal.health()!=traffic::JournalHealth::Ready ||
        !journal.snapshot() || journal.snapshot()->date!=20261218 ||
        journal.snapshot()->show!=13246 || journal.sequence()<12381 ||
        !journal.pendingCheckpointReady() || journal.pendingCount()>1 ||
        journal.oldestRetainedSequence()<session.floor || currentTimeMinute>=990 ||
        showStartMin!=1020 || officialShowNow()) return false;
    if (rtc.lostPower()) return false;
    const auto t=rtc.now();
    if (!t.isValid() || t.year()!=2026 || t.month()!=12 || t.day()!=18 ||
        t.hour()*60U+t.minute()>=990U) return false;
    if (hourlyCsvBusy() || archiveWorker.busy() || passageAudit.busy()) return true;
    if (!endpoint) {
        if (!productionCardMatches() || !persistCountState() || !verifyCurrentSDCheckpoint() ||
            guardBroken || clean.incident!=1709680824U) return false;
        endpoint=journal.sequence(); generation=probeGeneration;
    }
    const int image=carImageState();
    archiveHealth="COPYING_CAR_IMAGE";
    if (!image) return true;
    // Never stretch the authorization across a new count or storage fault.
    if (image<0 || endpoint!=journal.sequence() || generation!=probeGeneration) return false;
    if (!productionCardMatches() || !verifyCurrentSDCheckpoint() || guardBroken ||
        clean.incident!=1709680824U || generation!=probeGeneration) return false;
    const auto previous=clean;
    clean.first=journal.oldestRetainedSequence();clean.through=endpoint;
    clean.reviewedThrough=endpoint;clean.incident=clean.affectedThrough=0;
    clean.reason[0]=0;clean.tailEnd=clean.tailLength=clean.tailHash=0;
    if (!saveSDGuard()) {
        clean=previous;archiveHealth="SD_RECOVERY_STATE_UNAVAILABLE";return true;
    }
    journal.retainReviewedBalance(endpoint);
    guardDirty=false;finishRecoveryBeforeOpening=true;
    trackedFrom=endpoint+1;readyToReview=0;recoveryCursor=endpoint;
    checkedBankGeneration[0]=checkedBankGeneration[1]=0;
    archiveHealth="CAR_IMAGE_VERIFIED";
    publishMQTT((String(topic_base_path)+"/System/sd/health").c_str(),"OK",true);
    return true;
}

void serviceCleanNight() {
    static decltype(journal)::ReclaimProgress progress{};
    static uint32_t lastService=0;
    static bool haveRecord=false;
    static uint32_t scanningIncident=0;
    static traffic::JournalRecord record{};
    loadSDGuard();
    if (serviceCarImage()) return;
    if (servicePrebootPassageAudit()) return;
    if (scanningIncident != clean.incident) {
        scanningIncident=clean.incident;haveRecord=false;progress={};archiveWorker.invalidate();
    }
    if (!opened || !countsReady() || !sdAvailable || !guardLoaded || guardBroken) {
        archiveWorker.invalidate();haveRecord=false;progress={};
        archiveHealth=guardBroken?"SD_RECOVERY_STATE_UNAVAILABLE":!opened?"FLASH_NOT_READY":
            !sdAvailable?"SD_OFFLINE_FLASH_ONLY":!guardLoaded?"WAITING_FOR_SD_GUARD":"WAITING_FOR_COUNTS";return;
    }
    // Clean nights retain the normal midnight window. A storage incident
    // can also save evidence before opening. A hold never authorizes erase.
    // Check both clocks so a stale scheduler minute cannot extend the window.
    const unsigned opening=showStartMin>30 ? unsigned(showStartMin)-30U : 0U;
    const unsigned cutoff=opening<990U ? opening : 990U;
    const bool catchUp=(clean.incident || finishRecoveryBeforeOpening) &&
        currentTimeMinute<cutoff;
    if (currentTimeMinute>=360 && !catchUp) {archiveWorker.invalidate();haveRecord=false;progress={};
        archiveHealth=clean.incident?"SD_RECOVERY_REQUIRED":"IDLE";return;}
    if (millis()-lastService<100) return;
    lastService=millis();
    if (!rtcReady || rtc.lostPower()) {archiveHealth="WAITING_FOR_CLOCK";return;}
    const auto now=rtc.now();
    if (!now.isValid() || now.year()!=recordingYear() ||
        (now.hour()>=6 && (!catchUp || now.hour()*60U+now.minute()>=cutoff))) {archiveHealth="WAITING_FOR_WINDOW";return;}
    if (closingThrough) {verifyCleanClose();return;}
    if (guardDirty) {if (!saveSDGuard()) return;guardDirty=false;}
    const uint32_t date=now.year()*10000UL+now.month()*100UL+now.day();
    if (currentTimeMinute>=360 || now.hour()>=6) {
        if (!journal.snapshot()) {archiveHealth="NO_FLASH_CHECKPOINT";return;}
        if (journal.snapshot()->date!=date) {archiveHealth="CHECKPOINT_DATE_MISMATCH";return;}
        if (officialShowNow()) {archiveHealth="SHOW_ACTIVE";return;}
        if (hourlyCsvBusy()) {archiveHealth="WAITING_FOR_HOURLY_EXPORT";return;}
        // Pending data blocks automatic approval, never the independent
        // recovery copy. The incident branch always returns before erase.
        if (!clean.incident && journal.pendingBlocksCleanup()) {
            archiveHealth="UNASSIGNED_RECORD_HELD";return;
        }
    }
    if (readyToReview && readyToReview!=journal.sequence()) readyToReview=0;
    if (clean.incident && !recoveryCursor && !haveRecord && !productionCardMatches()) {
        archiveHealth="SD_CARD_MISMATCH";return;
    }
    if (verifyMixedPatrolBank(date)) return;
    uint32_t limit=clean.incident ? journal.sequence() : (bootThrough>clean.through?bootThrough:clean.through);
    archiveWorker.configure(recordingYear(),root(),session.floor);
    // The clean interval requires zero SD archive reads or writes. A legacy
    // or pre-reboot interval lacks that proof and uses exceptional recovery.
    if (!clean.incident && clean.covers(recoveryCursor+1)) recoveryCursor=clean.through;
    if (recoveryCursor<limit) {
        if (!haveRecord) haveRecord=journal.readAfter(recoveryCursor,record);
        if (haveRecord && record.sequence<=limit && !clean.incident &&
            record.sequence>clean.reviewedThrough && !clean.covers(record.sequence) && record.counts.date>=date) {
            // After a reboot a new-day survivor may be newer than the saved
            // close. Yesterday's independently verified bank can still retire.
            limit=recoveryCursor;
        } else if (haveRecord && record.sequence<=limit) {
            if (!clean.incident && clean.covers(record.sequence)) {
                recoveryCursor=clean.through;haveRecord=false;return;
            }
            if (!clean.incident && record.sequence>clean.reviewedThrough && record.sequence<=bootThrough && record.event.kind==1 &&
                !clean.covers(record.sequence)) {
                if (archiveWorker.isVerified(record)) {
                    rawVerifiedThrough=recoveryCursor=record.sequence;haveRecord=false;return;
                }
                if (archiveWorker.pending()) {archiveHealth="CHECKING_PREBOOT_HISTORY";return;}
                noteStorageIncident("PREBOOT_PASSAGE_UNCONFIRMED");return;
            }
            if (!archiveWorker.storeVerified(record)) {
                archiveHealth=archiveWorker.pending()?"SAVING_RECOVERY":"SD_WRITE_VERIFY_FAILED_RETRY";
                if (!archiveWorker.pending()) noteStorageIncident("RECOVERY_COPY_FAILED");
                return;
            }
            rawVerifiedThrough=recoveryCursor=record.sequence;haveRecord=false;archiveHealth="SAVING_RECOVERY";return;
        }
        haveRecord=false;
    }
    if (journal.health()!=traffic::JournalHealth::Ready && journal.health()!=traffic::JournalHealth::Full) {
        health=storeHealth();archiveHealth="FLASH_NOT_READY";return;
    }
    if (clean.incident) {
        // A passing media probe cannot authorize loss of the only copy. The
        // operator inspects/restores the CSVs before acknowledging this incident.
        if (recoveryCursor>=clean.affectedThrough && recoveryCursor) {
            const auto incident=clean.incident;
            if (!journal.pendingCheckpointReady()) {
                readyToReview=0;archiveHealth="UNASSIGNED_CHECKPOINT_REQUIRED";return;
            }
            if (!readyToReview && productionCardMatches() &&
                persistCountState() && verifyCurrentSDCheckpoint() && clean.incident==incident &&
                recoveryCursor==journal.sequence() && rawVerifiedThrough==recoveryCursor)
                readyToReview=recoveryCursor;
            archiveHealth=readyToReview?"RECOVERY_SAVED_NEEDS_REVIEW":"WAITING_FOR_SD_CHECKPOINT";
        } else archiveHealth="SD_RECOVERY_REQUIRED";
        return;
    }
    for(unsigned bank=0;bank<2;++bank) {
        const uint32_t last=journal.bankLastSequence(bank);
        if (!last || last>=journal.sequence() || last>limit || last>recoveryCursor) continue;
        if (checkedBankGeneration[bank]!=last) {
            // Reopen the card evidence before authorizing this generation,
            // including after a reboot between close and the first erase.
            if (!productionCardMatches() || !persistCountState() || !verifyCurrentSDCheckpoint() ||
                !cardHasPassageTail(clean.tailEnd,clean.tailLength,clean.tailHash)) {
                noteStorageIncident("SD_RELEASE_PROOF_FAILED");return;
            }
            checkedBankGeneration[bank]=last;return;
        }
        bool released;
        if (clean.covers(journal.bankFirstSequence(bank)) && clean.covers(last)) {
            released=journal.releaseCleanBankStep(bank,clean.first,clean.through);
        } else {
            BankReleaseProof proof;
            released=journal.reclaimStep(bank,proof,progress);
        }
        if (released) {
            progress={};
            if (!trafficJournalDurable()) persistCountState();
        }
        health=storeHealth();archiveHealth=released?"OK":"RELEASING_CLOSED_DAY";return;
    }
    if (journal.sequence()<=limit && recoveryCursor>=journal.sequence() && journal.needsNightlyCheckpoint()) {
        if (!journal.stageNightlyCheckpoint(now.unixtime(),bootId)) {health=storeHealth();archiveHealth="CHECKPOINT_FAILED";return;}
        return; // Keep daytime catch-up active until the old bank retires.
    }
    finishRecoveryBeforeOpening=false;
    archiveHealth="OK";health=storeHealth();
}

void serviceTrafficJournal(const JournalCatchUp* catchUp) {
    if (productionActive()) {serviceCleanNight();return;}
    static decltype(journal)::ReclaimProgress progress{};
    static uint32_t checkpointDate=0;
    static bool haveRecord=false;
    static traffic::JournalRecord record{};
    if (productionBlocked()) { archiveWorker.invalidate(); haveRecord=false; progress={}; return; }
    if(!opened){archiveWorker.invalidate();haveRecord=false;archiveHealth="FLASH_NOT_READY";return;}
    if(!sdAvailable || !countsReady()){
        archiveWorker.invalidate();haveRecord=false;progress={};
        archiveHealth=sdAvailable?"WAITING_FOR_BASELINE":"SD_OFFLINE_FLASH_ONLY";return;
    }
    // Retiring the last bank containing this backlog disarms catch-up across reboots.
    // Ordinary boots pass no override and avoid extra daytime SD or RTC access.
    const bool backlog = catchUp && journal.oldestRetainedSequence() >= catchUp->firstSequence &&
        journal.oldestRetainedSequence() <= catchUp->throughSequence &&
        journal.sequence() >= catchUp->throughSequence && currentTimeMinute < catchUp->stopMinute;
    if(currentTimeMinute>=360 && !backlog){
        archiveWorker.invalidate();haveRecord=false;progress={};archiveHealth="DEFERRED_UNTIL_MIDNIGHT";return;
    }
    if(millis()-lastArchiveMs<100)return;
    lastArchiveMs=millis();
    if(!rtcReady || rtc.lostPower()){archiveWorker.invalidate();haveRecord=false;progress={};archiveHealth="WAITING_FOR_CLOCK";return;}
    DateTime now=rtc.now();
    if(!now.isValid() || now.year()!=recordingYear()){
        archiveWorker.invalidate();haveRecord=false;progress={};archiveHealth="WAITING_FOR_CLOCK";return;
    }
    const uint32_t date=now.year()*10000UL+now.month()*100UL+now.day();
    const unsigned minute=now.hour()*60U+now.minute();
    const bool daytimeCatchUp = backlog && date==catchUp->date && minute<catchUp->stopMinute;
    if(minute>=360 && !daytimeCatchUp){
        archiveWorker.invalidate();haveRecord=false;progress={};archiveHealth="WAITING_FOR_WINDOW";return;
    }
    archiveWorker.configure(recordingYear(),root(),session.floor);
    if (!haveRecord) haveRecord=journal.readAfter(archivedThrough,record);
    if (haveRecord) {
        if (!archiveWorker.storeVerified(record)) {
            archiveHealth = archiveWorker.pending()
                ? (daytimeCatchUp ? "ARCHIVING_BEFORE_SHOW" : "ARCHIVING")
                : "SD_WRITE_VERIFY_FAILED_RETRY";
            return;
        }
        haveRecord=false;
        archivedThrough=record.sequence;
        archiveHealth=daytimeCatchUp ? "ARCHIVING_BEFORE_SHOW" : "OK";return;
    }
    // A full journal can still be read and retired after SD verification.
    const auto journalState = journal.health();
    if (journalState != traffic::JournalHealth::Ready && journalState != traffic::JournalHealth::Full) {
        progress={};health=storeHealth();archiveHealth="FLASH_NOT_READY";return;
    }
    for(unsigned bank=0;bank<2;++bank){
        const uint32_t last=journal.bankLastSequence(bank);
        if(!last || last>=journal.sequence() || last>archivedThrough)continue;
        uint32_t before=progress.slot;
        if(journal.reclaimStep(bank,archiveWorker,progress)){progress={};archiveHealth="OK";}
        else archiveHealth=(before!=progress.slot || journal.retiring() || archiveWorker.pending())?"VERIFYING_ARCHIVE":"RECLAIM_PENDING";
        health=storeHealth();return;
    }
    if(checkpointDate!=date && journal.sequence()==archivedThrough && journal.needsNightlyCheckpoint()){
        if(!journal.stageNightlyCheckpoint(now.unixtime(),bootId)){
            health=storeHealth();archiveHealth="CHECKPOINT_FAILED";return;
        }
        checkpointDate=date;
    }
    archiveHealth="OK";health=storeHealth();
}

uint32_t journalCorrectionNonce(){initializeTrafficJournal();return opened?journal.correctionNonce():0;}
void carryJournalPending(uint32_t pending){initializeTrafficJournal();if(opened)journal.carryPending(pending);}
bool appendTrafficCorrection(const traffic::CountRecord& counts,uint32_t nonce) {
    initializeTrafficJournal();
    if(nonce<=journal.correctionNonce())return false;
    traffic::JournalEvent event{};event.kind=6;event.bootId=bootId;
    event.localEpoch=countEventTime().unixtime();event.endUptimeMs=millis();event.correctionEpoch=nonce;
    auto result=journal.append(event,counts);
    durable=result==traffic::JournalAppend::Durable;health=storeHealth();return durable;
}

void activateTrafficVehicleEvent(){vehicle.beforeDaily=totalDailyCars;vehicle.beforeShow=totalShowCars;vehiclePending=true;}

const char* trafficJournalArchiveHealth(){return archiveHealth;}
uint32_t trafficJournalFreeRecords(){return opened?journal.availableSlots():0;}

// Archive records still present in either flash bank are required by the
// independent bank-reclamation verification. Never remove them, even if old.
bool removeRetiredJournalArchive(const String& path) {
    if(productionActive())return false; // Production records are the source of historical occupancy reports.
    if(!opened || !durable || !sdAvailable || !countsReady() || strcmp(health,"OK") ||
       strcmp(archiveHealth,"OK") || !rtcReady || rtc.lostPower())return false;
    const String prefix=String(seasonFolder)+"/TrafficJournal/";
    if(!path.startsWith(prefix) || path.length()!=prefix.length()+14 || !path.endsWith(".bin"))return false;
    uint64_t parsed=0;
    for(unsigned i=0;i<10;++i){char c=path[prefix.length()+i];if(c<'0'||c>'9')return false;parsed=parsed*10+c-'0';}
    uint32_t oldest=journal.oldestRetainedSequence();
    if(!parsed || parsed>UINT32_MAX || !oldest || parsed>=oldest)return false;
    DateTime now=rtc.now();if(!now.isValid() || now.year()!=recordingYear())return false;
    uint32_t today=now.year()*10000UL+now.month()*100UL+now.day();
    const auto* snapshot=journal.snapshot();
    if(!snapshot || snapshot->date!=today)return false;
    traffic::JournalRecord old{};File f=recordingOpen(path,FILE_READ);
    bool valid=f && f.size()==sizeof(old) && f.read(reinterpret_cast<uint8_t*>(&old),sizeof(old))==sizeof(old);
    f.close();
    if(!valid || !traffic::validJournalRecord(old) || old.sequence!=parsed ||
       (old.event.kind==2 || old.event.kind==7) || !old.counts.date || old.counts.date/10000!=static_cast<uint32_t>(recordingYear()) ||
       old.counts.date>=today)return false;
    // No journal append/erase occurs here. Retirement boundary only advances.
    if(!sdAvailable || journal.health()!=traffic::JournalHealth::Ready ||
       parsed>=journal.oldestRetainedSequence())return false;
    return recordingRemove(path);
}

namespace {
bool validSession(const SessionReceipt& r) {
    return r.phase>=Requested && r.phase<=Ready && r.floor && traffic::countDateValid(r.date) &&
        r.checksum==traffic::countChecksum(r);
}
bool saveSession(SessionReceipt next) {
    next.checksum=traffic::countChecksum(next);
    SessionReceipt check{};
    if(sessionPrefs.putBytes("receipt",&next,sizeof(next))!=sizeof(next) ||
       sessionPrefs.getBytes("receipt",&check,sizeof(check))!=sizeof(check) ||
       memcmp(&next,&check,sizeof(check))) {
        sessionFault=true;sessionStatus="RECEIPT_WRITE_FAILED_REBOOT";return false;
    }
    session=next;return true;
}
}
void initializeProductionSession() {
    if(!sessionPrefs.begin("traffic-session",false)) {
        sessionFault=true;sessionStatus="SESSION_NVS_UNAVAILABLE";return;
    }
    if(!sessionPrefs.isKey("receipt"))return;
    if(sessionPrefs.getBytes("receipt",&session,sizeof(session))!=sizeof(session) || !validSession(session)) {
        sessionFault=true;sessionStatus="INVALID_SESSION_RECEIPT";return;
    }
    sessionStatus=session.phase==Ready?"READY":"RESUMING";
}
uint32_t productionStartDate(){return session.date;}
bool productionRequested(){return !sessionFault && session.phase!=Test && session.date/10000==static_cast<uint32_t>(recordingYear());}
bool productionBlocked(){return sessionFault || (session.phase!=Test && session.phase!=Ready);}
bool productionActive(){return productionRequested() && session.phase==Ready;}

bool requestProductionSession() {
    if(sessionFault)return false;
    if(productionRequested())return true;
    if(!productionDateMatches())return false;
    if(!opened || !journal.snapshot() || !countEventClockValid() || !countsReady() ||
       journal.health()!=traffic::JournalHealth::Ready || !journal.availableSlots()) {
        sessionStatus="REQUEST_REJECTED_CHECK_CLOCK_COUNTS_JOURNAL";return false;
    }
    DateTime now=rtc.now();
    uint32_t date=now.year()*10000UL+now.month()*100UL+now.day();
    archivedThrough=0; // Verify the mounted card from the oldest retained record.
    if(!saveSession({Requested,journal.sequence()+1,date,0}))return false;
    sessionStatus="ARCHIVING_TEST";return true;
}
void serviceProductionSession() {
    if (archiveWorker.busy()) return;
    if(sessionFault || productionActive())return;
    static uint32_t lastAttempt=0;
    if(millis()-lastAttempt<(productionRequested()?100UL:1000UL))return;
    lastAttempt=millis();
    if(!productionRequested()) {
        if(!productionDateMatches()) {
            sessionStatus=countEventClockValid() && recordingShowStart().unixtime()>rtc.now().unixtime() ? "TEST_WAITING_FOR_START_DATE":"TEST";
            return;
        }
        if(!requestProductionSession())return;
    }
    if(session.date/10000!=static_cast<uint32_t>(recordingYear())){sessionStatus="SESSION_YEAR_CONFLICT";return;}
    if(SD.cardType()==CARD_NONE || !opened){sessionStatus="WAITING_FOR_SD_OR_FLASH";return;}
    String active=String("/")+root()+"/"+String(recordingYear()), archive=active+"-TEST";
    if(session.phase==Requested) {
        // Normal season writes are frozen. The directory rename is the only move.
        // Its two possible final names distinguish a power cut before/after FAT rename.
        if(SD.exists(active)) {
            if(SD.exists(archive)){sessionStatus="TEST_ARCHIVE_NAME_CONFLICT";return;}
            if(!archiveProductionTestFolder(active)){sessionStatus="TEST_ARCHIVE_RENAME_FAILED";return;}
        }
        if(!SD.exists(archive) || SD.exists(active)){sessionStatus="TEST_ARCHIVE_MISSING";return;}
        auto next=session;next.phase=Archived;
        if(!saveSession(next))return;
    }
    if(!SD.exists(archive)){sessionStatus="WAITING_FOR_TEST_CARD";return;}
    if(!SD.exists(active) && !makeProductionFolder(active)){sessionStatus="PRODUCTION_FOLDER_FAILED";return;}
    // Finish copying each retained test record, including flash-only backlog.
    traffic::JournalRecord row{};
    if(journal.readAfter(archivedThrough,row) && row.sequence<session.floor) {
        traffic::SdJournalArchive<fs::SDFS> sink(SD,recordingYear(),root(),session.floor);
        if(!sink.storeVerified(row)){sessionStatus="TEST_ARCHIVE_VERIFY_FAILED";return;}
        archivedThrough=row.sequence;return;
    }
    if(journal.health()!=traffic::JournalHealth::Ready){sessionStatus="JOURNAL_REVIEW_REQUIRED";return;}
    if(journal.sequence()<session.floor) {
        const auto* old=journal.snapshot();
        if(!old || old->sequence==UINT32_MAX){sessionStatus="TEST_BASELINE_INVALID";return;}
        traffic::CountRecord zero{};zero.magic=0x4d534232;zero.sequence=old->sequence+1;
        zero.date=session.date;zero.officialComplete=1;zero.checksum=traffic::countChecksum(zero);
        traffic::JournalEvent marker{};marker.kind=7;marker.bootId=bootId;marker.localEpoch=rtc.now().unixtime();
        if(!officialSeriesCanStart())marker.flags|=4; // Cutover during or after admission.
        if(journal.append(marker,zero)!=traffic::JournalAppend::Durable){sessionStatus="SESSION_MARKER_FAILED";return;}
    }
    auto marker=journal.latest();
    if(!marker || marker->sequence!=session.floor || marker->event.kind!=7){sessionStatus="SESSION_MARKER_CONFLICT";return;}
    // Verify the SD baseline and marker before publishing Ready. Retrying these
    // writes is safe because production vehicles cannot commit in this phase.
    traffic::SdJournalArchive<fs::SDFS> sink(SD,recordingYear(),root(),session.floor);
    if(!sink.storeVerified(*marker)){sessionStatus="SESSION_MARKER_SD_FAILED";return;}
    File f=openProductionBaseline(active,FILE_WRITE);
    size_t n=f?f.write(reinterpret_cast<const uint8_t*>(&marker->counts),sizeof(marker->counts)):0;
    f.flush();f.close();
    traffic::CountRecord check{};
    f=openProductionBaseline(active,FILE_READ);
    bool valid=f && n==sizeof(check) && f.size()==sizeof(check) &&
        f.read(reinterpret_cast<uint8_t*>(&check),sizeof(check))==sizeof(check) &&
        !memcmp(&check,&marker->counts,sizeof(check));
    f.close();
    if(!valid){sessionStatus="SESSION_BASELINE_SD_FAILED";return;}
    auto next=session;next.phase=Ready;
    if(!saveSession(next))return;
    durable=true;health=storeHealth();sdAvailable=true;vehiclePending=false;
    resetSessionRam();applyRecordingCalendar();restoreCountState();
    saveDailyTotal();saveShowTotal();saveHourlyCounts();
    sessionStatus=countsReady()?"READY":"READY_WAITING_FOR_COUNT_RESTORE";publishCountHealth();
}

bool productionCardMatches() {
    if(!productionActive())return true;
    char path[80];
    snprintf(path,sizeof(path),"/%s/%04d/TrafficJournal/%010lu.bin",root(),recordingYear(),(unsigned long)session.floor);
    File f=readProductionCardMarker(path);traffic::JournalRecord marker{};
    bool ok=f && f.size()==sizeof(marker) &&
        f.read(reinterpret_cast<uint8_t*>(&marker),sizeof(marker))==sizeof(marker) &&
        traffic::validJournalRecord(marker) && marker.sequence==session.floor &&
        marker.event.kind==7 && marker.counts.date==session.date;
    f.close();rejectedSessionCard=!ok;
    sessionStatus=ok?"READY":"READY_FLASH_ONLY_CHECK_SESSION_CARD";
    return ok;
}
bool productionCardRejected(){return rejectedSessionCard;}

bool commitClosingCheckpoint() {
    if(!productionActive())return !productionBlocked();
    auto counts=journal.snapshot();
    if(!counts || counts->date!=officialCountDate() || counts->daily!=static_cast<uint32_t>(totalDailyCars) ||
       counts->show!=static_cast<uint32_t>(totalShowCars))return false;
    // Closing metadata is administrative. Never count it as a vehicle.
    traffic::JournalEvent close{};close.kind=8;close.bootId=bootId;close.localEpoch=rtc.now().unixtime();
    close.beforeShow=effectiveShowEnd();close.flags=beamCaptureDropped()?1:0;
    if(sessionPrefs.getBool("clock-gap",false))close.flags|=2;
    auto last=journal.latest();
    if(last && last->event.kind==8 && last->counts.date==counts->date &&
       last->event.beforeShow==close.beforeShow)return true;
    if(journal.append(close,*counts)!=traffic::JournalAppend::Durable)return false;
    if(close.flags&2)sessionPrefs.remove("clock-gap");
    return true;
}

void setupOccupancyRoutes() {
    server.on("/occupancy.html",HTTP_GET,[](AsyncWebServerRequest* request) {
        if (productionActive()) { request->redirect("/");return; }
        request->send(request->beginResponse(200,"text/html",occupancyPage));
    });
    server.on("/occupancyJournal",HTTP_GET,[](AsyncWebServerRequest* request) {
        // Serve immutable verified SD records only. The browser combines the two
        // device streams; no network request or full-season scan runs in the detector.
        if(!productionActive() || !sdAvailable) {
            request->send(503,"text/plain","Production recovery files are unavailable.");return;
        }
        if(!request->hasParam("first")) {
            char json[224];snprintf(json,sizeof(json),
                "{\"floor\":%lu,\"last\":%lu,\"cleanThrough\":%lu,\"incident\":%lu,\"device\":\"%s\"}",
                (unsigned long)session.floor,(unsigned long)rawVerifiedThrough,
                (unsigned long)clean.through,(unsigned long)clean.incident,THIS_MQTT_CLIENT);
            auto* response=request->beginResponse(200,"application/json",json);
            response->addHeader("Access-Control-Allow-Origin","*");request->send(response);return;
        }
        uint32_t first=strtoul(request->getParam("first")->value().c_str(),nullptr,10);
        int count=request->hasParam("count")?request->getParam("count")->value().toInt():1;
        const uint32_t latest=journal.sequence();
        if(first<session.floor || count<1 || count>16 || first>latest ||
           static_cast<uint32_t>(count-1)>latest-first){request->send(400,"text/plain","Invalid archive range");return;}
        auto* response=request->beginResponseStream("application/octet-stream");
        response->addHeader("Access-Control-Allow-Origin","*");
        for(int i=0;i<count;++i) {
            char path[96];snprintf(path,sizeof(path),"%s/TrafficJournal/%010lu.bin",seasonFolder,(unsigned long)(first+i));
            traffic::JournalRecord record{};File f=recordingOpen(path,FILE_READ);
            bool ok=f && f.size()==sizeof(record) && f.read(reinterpret_cast<uint8_t*>(&record),sizeof(record))==sizeof(record);
            f.close();
            if(!ok || record.sequence!=first+i || !traffic::validJournalRecord(record))break;
            response->write(reinterpret_cast<const uint8_t*>(&record),sizeof(record));
        }
        // A short response is explicitly rejected by the report reader.
        request->send(response);
    });
}

void noteUnqualifiedClock() {
    // No passage row or invented date. Persist one incident until an official
    // close records the uncertainty in the immutable nightly evidence.
    if(!sessionPrefs.getBool("clock-gap",false))sessionPrefs.putBool("clock-gap",true);
}
