#pragma once
#include "ClosedPassageAudit.h"
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace traffic {
// One read-only job. Flash ownership, the NVS receipt and every release
// decision stay on the Arduino loop. No passage waits for a CSV scan.
template<class Flash,class FS> class DeferredClosedPassageAudit {
    enum State { Idle, Reading, Passed, Failed };
    Flash& flash;
    FS& fs;
    ClosedPassageRange range{};
    ClosedPassageCard card{};
    bool requireClose=false;
    DayCloseProof verified{};
    std::atomic<State> state{Idle};
    static void work(void* context) {
        auto& self=*static_cast<DeferredClosedPassageAudit*>(context);
        bool ok=self.state.load(std::memory_order_acquire)==Reading &&
            (self.requireClose ? auditHeldShows(self.flash,self.fs,self.range,self.verified)
                               : auditClosedPassages(self.flash,self.fs,self.range)) &&
            auditCardWitnesses(self.fs,self.range,self.card);
        self.state.store(ok?Passed:Failed,std::memory_order_release);
        vTaskDelete(nullptr);
    }
public:
    DeferredClosedPassageAudit(Flash& store,FS& card):flash(store),fs(card){}
    bool busy() const {return state.load(std::memory_order_acquire)==Reading;}
    void start(const ClosedPassageRange& job,const ClosedPassageCard& witnesses,bool checkClose=false) {
        requireClose=checkClose;verified={};
        range=job;card=witnesses;
        state.store(Reading,std::memory_order_release);
        if (xTaskCreate(work,"passage-audit",8192,this,tskIDLE_PRIORITY+1,nullptr)!=pdPASS)
            state.store(Failed,std::memory_order_release);
    }
    bool result(DayCloseProof* proof=nullptr) {
        if (state.exchange(Idle,std::memory_order_acq_rel)!=Passed) return false;
        if (proof) *proof=verified;
        return true;
    }
};
}
