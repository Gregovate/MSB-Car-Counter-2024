// A seasonal CSV is a projection of the count journal. Render and verify it
// a block at a time so even a long season cannot monopolize the detector.
#include "traffic/Firmware.h"

namespace {
struct HourlyRow {
    String path;
    String text; // One date plus its 24 absolute bucket values.
};
HourlyRow active;
// Keep the event date and absolute buckets in RAM across a midnight rollover.
uint32_t pendingDate=0;
unsigned int pendingHours[24]{};
String pendingPath;
enum class Phase { Idle, Ready, Writing, Verifying };
Phase phase=Phase::Idle;
File original, staged;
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
    reportHourlyExportStatus(status);
}

bool beginHourlyPass() {
    used=0;
    replaced=false;
    original=recordingOpen(active.path,FILE_READ);
    staged=recordingOpen(active.path+".pending",phase==Phase::Writing ? FILE_WRITE : FILE_READ);
    return original && staged;
}

void takePendingHourlyRow() {
    char date[16];
    snprintf(date,sizeof(date),"%04u-%02u-%02u",
             unsigned(pendingDate/10000),unsigned(pendingDate/100%100),unsigned(pendingDate%100));
    active.path=pendingPath;
    active.text=date;
    for (unsigned value:pendingHours) active.text+=","+String(value);
    active.text+="\n";
    pendingSaveHourly=false;
}
}

bool hourlyCsvBusy() { return pendingSaveHourly || phase!=Phase::Idle || active.text.length(); }

void saveHourlyCounts() {
    if (!countsReady()) { reportHourlyExportStatus("SKIPPED_RESTORE_FAILED"); return; }
    const DateTime now=countEventTime();
    const uint32_t date=now.year()*10000UL+now.month()*100UL+now.day();
    if (pendingSaveHourly && pendingDate!=date && !active.text.length())
        takePendingHourlyRow(); // Preserve the closed date before replacing its buckets.
    pendingDate=date;
    pendingPath=seasonFolder;
    pendingPath+=fileName5;
    const auto& hours=productionActive() ? officialHourly : hourlyCount;
    memcpy(pendingHours,hours,sizeof(pendingHours));
    pendingSaveHourly=true;
}

void onHourlyCsvHeartbeat() {
    // Only the scheduled heartbeat can authorize one export. Reconnects and
    // repeated loop calls cannot consume the next pending row.
    if (phase!=Phase::Idle || !sdAvailable || !countsReady() || productionCardRejected()) return;
    if (!active.text.length()) {
        if (!pendingSaveHourly) return;
        takePendingHourlyRow();
    }
    phase=Phase::Ready;
}

void serviceHourlyCsv() {
    if (phase==Phase::Idle) return;
    if (!sdAvailable || !countsReady() || productionCardRejected()) {
        retryHourly("INTERRUPTED_KEEP_FILE");
        return;
    }
    if (phase==Phase::Ready) {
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
    reportHourlyExportStatus("OK");
}
