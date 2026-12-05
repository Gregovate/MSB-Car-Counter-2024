#pragma once
#include "JournalStore.h"

// Greg's December 4 Car-only boot operation. There is no network erase command.
void serviceCarDec4Boot();
const char* carDec4BootStatus();

namespace car_dec4 {
inline bool inWindow(unsigned date, unsigned minute) {
    return date == 20261204 && minute >= 360 && minute < 16 * 60 + 30;
}
inline bool matchesClose(const traffic::CountRecord& closed) {
    if (!traffic::validCountRecord(closed) || closed.date != 20261203 ||
        !closed.officialComplete || closed.show != 4420) return false;
    uint64_t entries = 0;
    for (auto n : closed.official) entries += n;
    return entries == 460;
}
inline bool matchesLive(const traffic::CountRecord& sd, const traffic::CountRecord* flash) {
    if (!flash || !traffic::validCountRecord(sd) || sd.date != 20261204 ||
        sd.show != 4420 || !sd.officialComplete || memcmp(&sd, flash, sizeof(sd))) return false;
    for (auto n : sd.official) if (n) return false;
    return true;
}

template<class Store, class Yield>
bool release(traffic::JournalStore<Store>& journal, const traffic::CountRecord& saved,
             uint32_t through, uint32_t epoch, Yield yield) {
    if (!through || !matchesLive(saved, journal.snapshot()) || journal.pendingCount() ||
        journal.sequence() < through) return false;
    const uint32_t nonce = journal.correctionNonce();
    // Cutoff is frozen in NVS before any erase. A newer passage can never
    // authorize throwing away the newer bank during an interrupted retry.
    for (unsigned pass = 0; pass < 2 * (traffic::journalBankBytes / 4096 + 3); ++pass) {
        const uint32_t first = journal.oldestRetainedSequence();
        if (!first) return false;
        if (first > through)
            return matchesLive(saved, journal.snapshot()) && journal.correctionNonce() == nonce;
        const unsigned oldest = first == journal.bankFirstSequence(0) ? 0 : 1;
        const uint32_t last = journal.bankLastSequence(oldest);
        if (last > through) return false;
        if (last == journal.sequence()) {
            if (journal.availableSlots() == 2 * traffic::journalSlots - 1 &&
                journal.latest()->event.kind == 3) return true;
            // Move the full dated state to the empty bank, with its correction
            // watermark, before releasing the bank holding the original.
            if (!journal.stageNightlyCheckpoint(epoch, 0)) return false;
        } else {
            const bool done = journal.releaseCleanBankStep(oldest, first, through);
            if (!done && !journal.retiring()) return false;
            if (journal.health() != traffic::JournalHealth::Ready) return false;
        }
        yield();
    }
    return false;
}
}
