#pragma once
#include "JournalStore.h"

namespace traffic {
// Immutable proof for a contiguous interval observed by the running firmware.
// A fresh boot cannot vouch for prior unsealed records. They use the existing
// independent recovery archive if they must be released.
struct CleanNightReceipt {
    uint32_t magic=0x53445231U, floor=0, sessionDate=0, first=0, through=0;
    uint32_t incident=0, affectedThrough=0, reviewedThrough=0;
    uint32_t tailEnd=0,tailLength=0,tailHash=0;
    char reason[48]{};
    uint32_t checksum=0;
    bool covers(uint32_t seq) const {return first && seq>=first && seq<=through;}
    bool valid() const {
        return magic==0x53445231U && ((first==0 && through==0) || (first && first<=through)) &&
            tailLength<=128 && tailEnd>=tailLength && (incident || !affectedThrough) && reason[sizeof(reason)-1]==0 && checksum==journalHash(this,offsetof(CleanNightReceipt,checksum));
    }
};
}
