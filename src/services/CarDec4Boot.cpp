#include "traffic/Firmware.h"
#include "traffic/CarDec4Boot.h"
#include "traffic/CleanNightReceipt.h"
#include "traffic/Esp32JournalPartition.h"
#include <Preferences.h>

namespace {
const char* bootResult = "OUTSIDE_WINDOW";
// Read only existing, fixed-size production files. No directory or passage-log scan.
bool readCarBootRecord(const char* path, traffic::CountRecord& value) {
    File file = recordingOpen(path, FILE_READ);
    return file && file.size() == sizeof(value) &&
        file.read(reinterpret_cast<uint8_t*>(&value), sizeof(value)) == sizeof(value) &&
        traffic::validCountRecord(value);
}
bool carBootGuardClear() {
    Preferences guard;
    if (!guard.begin("traffic-sdguard", false)) return false;
    if (!guard.isKey("state")) return true; // The installed .5 predates the incident latch.
    traffic::CleanNightReceipt receipt{};
    return guard.getBytes("state", &receipt, sizeof(receipt)) == sizeof(receipt) &&
        receipt.valid() && !receipt.incident;
}
}

const char* carDec4BootStatus() { return bootResult; }

void serviceCarDec4Boot() {
    if (!rtcReady || rtc.lostPower() || !productionActive()) { bootResult="WAITING_FOR_PRODUCTION_CLOCK";return; }
    const DateTime now = rtc.now();
    const unsigned date = now.year()*10000U + now.month()*100U + now.day();
    if (!now.isValid() || !car_dec4::inWindow(date, now.hour()*60U + now.minute())) return;
    Preferences action;
    bootResult="NVS_UNAVAILABLE";
    if (!action.begin("car-dec4-clean", false)) return;
    if (action.getBool("done", false)) { bootResult="ALREADY_COMPLETED";return; }
    bootResult="CHECK_PRODUCTION_SD";
    if (!SD.begin(PIN_SPI_CS, SPI, 4000000) || !productionCardMatches() || !carBootGuardClear()) return;

    bootResult="CHECK_DEC3_CLOSE";
    traffic::CountRecord closed{}, a{}, b{};
    if (!readCarBootRecord("/CC/2026/ClosedCounts-20261203.bin", closed) ||
        !car_dec4::matchesClose(closed)) return;
    bootResult="CHECK_LIVE_CHECKPOINT";
    const bool hasA = readCarBootRecord("/CC/2026/CountState.a", a);
    const bool hasB = readCarBootRecord("/CC/2026/CountState.b", b);
    if ((!hasA && !hasB) ||
        (hasA && hasB && a.sequence == b.sequence && memcmp(&a, &b, sizeof(a)))) return;
    const auto& current = hasA && (!hasB || a.sequence >= b.sequence) ? a : b;
    traffic::Esp32JournalPartition partition;
    traffic::JournalStore<traffic::Esp32JournalPartition> journal(partition);
    if (!partition.begin() || !journal.open(true) || !car_dec4::matchesLive(current, journal.snapshot()) ||
        journal.pendingCount()) return;
    uint32_t through = action.getUInt("through", 0);
    if (!through) {
        bootResult="CHECK_ORIGINAL_BACKLOG";
        traffic::JournalRecord oldest{};
        if (action.isKey("through") || !journal.readAfter(0, oldest) ||
            !traffic::validCountRecord(oldest.counts) || oldest.counts.date >= date) return;
        through = journal.sequence();
        if (action.putUInt("through", through) != sizeof(through) || action.getUInt("through", 0) != through) return;
    }
    bootResult="RELEASE_INCOMPLETE";
    if (car_dec4::release(journal, current, through, now.unixtime(), [] { delay(1); })) {
        action.putBool("done", true);
        bootResult="COMPLETED";
        Serial.printf("Dec 4 Car cleanup verified: %lu free journal records\n",
                      static_cast<unsigned long>(journal.availableSlots()));
    }
}
