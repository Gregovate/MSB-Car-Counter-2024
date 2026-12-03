#pragma once
#include "SdJournalArchive.h"
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace traffic {
// The Arduino loop owns the flash journal, the retirement cursor and every
// erase decision. The worker owns only a copy of one immutable SD request.
template<class Filesystem> class DeferredJournalArchive {
    enum class State : uint8_t { Idle, Working, Done };
    std::atomic<State> state{State::Idle};
    TaskHandle_t worker = nullptr;
    Filesystem& fs;
    JournalRecord record{};
    unsigned year = 0, floor = 0;
    const char* root = nullptr; // Both device roots are string literals.
    bool copying = false, verified = false, discard = false;
    bool waiting = false;
    unsigned requestYear = 0, requestFloor = 0;
    const char* requestRoot = nullptr;

    static void work(void* argument) {
        auto& self = *static_cast<DeferredJournalArchive*>(argument);
        for (;;) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            if (self.state.load(std::memory_order_acquire) != State::Working) continue;
            SdJournalArchive<Filesystem> archive(self.fs, self.year, self.root, self.floor);
            self.verified = self.copying ? archive.storeVerified(self.record)
                                         : archive.isVerified(self.record);
            self.state.store(State::Done, std::memory_order_release);
        }
    }

    bool submit(const JournalRecord& next, bool copy) {
        State current = state.load(std::memory_order_acquire);
        waiting = current == State::Working;
        if (waiting) return false;
        if (current == State::Done) {
            const bool matches = !discard && copy == copying && year == requestYear &&
                floor == requestFloor && !strcmp(root, requestRoot) &&
                !memcmp(&next, &record, sizeof(record));
            state.store(State::Idle, std::memory_order_relaxed);
            if (matches) return verified;
        }
        if (!worker && xTaskCreate(work, "sd-archive", 4096, this, tskIDLE_PRIORITY+1, &worker) != pdPASS)
            return false;
        record = next;
        year = requestYear; floor = requestFloor; root = requestRoot;
        copying = copy; discard = false; waiting = true;
        state.store(State::Working, std::memory_order_release);
        xTaskNotifyGive(worker);
        return false;
    }
public:
    explicit DeferredJournalArchive(Filesystem& filesystem) : fs(filesystem) {}
    void configure(unsigned activeYear, const char* activeRoot, unsigned activeFloor) {
        requestYear = activeYear; requestRoot = activeRoot; requestFloor = activeFloor;
    }
    void invalidate() { discard = true; }
    bool pending() const { return waiting; }
    bool busy() const { return state.load(std::memory_order_acquire) == State::Working; }
    bool storeVerified(const JournalRecord& r) { return submit(r, true); }
    bool isVerified(const JournalRecord& r) { return submit(r, false); }
};
}
