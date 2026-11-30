// A seasonal CSV is a projection of the count journal. Render and verify it
// a block at a time so even a long season cannot monopolize the detector.
#include "traffic/Firmware.h"

namespace {
struct HourlyRow {
    String path;
    String text; // One date plus its 24 absolute bucket values.
};
HourlyRow active, pending;
enum class Phase { Idle, Writing, Verifying };
Phase phase=Phase::Idle;
File original, staged;
uint32_t nextAttempt=0;
char line[512]; // A date and 24 uint32_t values fit in 276 bytes including CRLF.
size_t used=0;
bool replaced=false;

bool emitBytes(const char* data, size_t length) {
    if (phase==Phase::Writing)
        return staged.write(reinterpret_cast<const uint8_t*>(data),length)==length;
    uint8_t check[512];
    return staged.read(check,length)==length && memcmp(check,data,length)==0;
}

bool emitLine() {
    const bool match=used>=11 && line[10]==',' && !memcmp(line,active.text.c_str(),10);
    if (match && replaced) return false; // Ambiguous duplicate date: keep original.
    if (match) replaced=true;
    const bool ok=match ? emitBytes(active.text.c_str(),active.text.length()) : emitBytes(line,used);
    used=0;
    return ok;
}

void retryHourly(const char* status) {
    original.close();
    staged.close();
    phase=Phase::Idle;
    nextAttempt=millis()+5000UL;
    reportHourlyExportStatus(status);
}

bool beginHourlyPass() {
    used=0;
    replaced=false;
    original=recordingOpen(active.path,FILE_READ);
    staged=recordingOpen(active.path+".pending",phase==Phase::Writing ? FILE_WRITE : FILE_READ);
    return original && staged;
}
}

void saveHourlyCounts() {
    if (!countsReady()) { reportHourlyExportStatus("SKIPPED_RESTORE_FAILED"); return; }
    const DateTime now=countEventTime();
    char date[16];
    snprintf(date,sizeof(date),"%04d-%02d-%02d",now.year(),now.month(),now.day());
    HourlyRow row;
    row.path=String(seasonFolder)+fileName5;
    row.text=date;
    const auto& hours=productionActive() ? officialHourly : hourlyCount;
    for (unsigned value:hours) row.text+=","+String(value);
    row.text+="\n";
    // Retain the old date if rollover precedes the first idle export.
    if (!active.text.length() && pending.text.length() &&
        memcmp(pending.text.c_str(),row.text.c_str(),10)) active=pending;
    pending=row;
}

void serviceHourlyCsv() {
    if (!sdAvailable || !countsReady() || productionCardRejected()) {
        if (phase!=Phase::Idle) retryHourly("INTERRUPTED_KEEP_FILE");
        return;
    }
    if (phase==Phase::Idle) {
        if (!pending.text.length() && !active.text.length()) return;
        if (nextAttempt && static_cast<int32_t>(millis()-nextAttempt)<0) return;
        if (!active.text.length()) { active=pending; pending=HourlyRow{}; }
        if (!recordingPathWritable(active.path)) { retryHourly("PATH_BLOCKED"); return; }
        if (!persistCountState() || !recoverHourlyExport(active.path)) {
            retryHourly("SKIPPED_CHECKPOINT_FAILED"); return;
        }
        phase=Phase::Writing;
        if (!beginHourlyPass()) retryHourly("OPEN_FAILED_KEEP_FILE");
        return;
    }
    // Each call consumes at most one block, regardless of file size.
    uint8_t input[256];
    const size_t remaining=original.size()-original.position();
    if (remaining) {
        const size_t n=remaining<sizeof(input) ? remaining : sizeof(input);
        if (original.read(input,n)!=n) { retryHourly("READ_FAILED_KEEP_FILE"); return; }
        for (size_t i=0;i<n;++i) {
            if (used==sizeof(line)) { retryHourly("INVALID_ROW_KEEP_FILE"); return; }
            line[used++]=static_cast<char>(input[i]);
            if (input[i]=='\n' && !emitLine()) { retryHourly("WRITE_VERIFY_FAILED"); return; }
        }
        return;
    }
    // Normalize an unterminated last line before appending another date.
    if (used) {
        if (used==sizeof(line)) { retryHourly("INVALID_ROW_KEEP_FILE"); return; }
        line[used++]='\n';
        if (!emitLine()) { retryHourly("WRITE_VERIFY_FAILED"); return; }
    }
    if (!replaced && !emitBytes(active.text.c_str(),active.text.length())) {
        retryHourly("WRITE_VERIFY_FAILED"); return;
    }
    original.close();
    if (phase==Phase::Writing) {
        staged.flush(); staged.close();
        phase=Phase::Verifying;
        if (!beginHourlyPass()) retryHourly("OPEN_FAILED_KEEP_FILE");
        return;
    }
    const bool complete=staged.position()==staged.size();
    staged.close();
    if (!complete) { retryHourly("WRITE_VERIFY_FAILED"); return; }
    const String previous=active.path+".previous";
    if ((SD.exists(previous) && !recordingRemove(previous)) ||
        !recordingRename(active.path,previous)) { retryHourly("BACKUP_FAILED"); return; }
    if (!recordingRename(active.path+".pending",active.path)) {
        recoverHourlyExport(active.path); retryHourly("REPLACE_FAILED"); return;
    }
    active=HourlyRow{};
    phase=Phase::Idle;
    nextAttempt=millis()+5000UL;
    reportHourlyExportStatus("OK");
}
