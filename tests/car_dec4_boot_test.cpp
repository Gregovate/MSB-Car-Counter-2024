#define main journal_regression_main
#include "journal_store_test.cpp"
#undef main
#include "traffic/CarDec4Boot.h"

int main() {
    assert(car_dec4::inWindow(20261204,360) && car_dec4::inWindow(20261204,989));
    assert(!car_dec4::inWindow(20261204,990) && !car_dec4::inWindow(20261205,800));
    auto closed=showCounts(460);closed.date=20261203;closed.show=4420;
    closed.checksum=countChecksum(closed);assert(car_dec4::matchesClose(closed));
    auto wrong=closed;wrong.official[17]++;wrong.checksum=countChecksum(wrong);
    assert(!car_dec4::matchesClose(wrong));
    Flash base;JournalStore<Flash> original(base);assert(original.open(true));
    JournalEvent event{};event.kind=1;
    for(unsigned i=0;i<2200;++i)assert(original.append(event,closed)==JournalAppend::Durable);
    auto live=closed;live.date=20261204;live.sequence++;live.daily=3;
    memset(live.official,0,sizeof(live.official));memset(live.hourly,0,sizeof(live.hourly));
    live.hourly[8]=3;live.checksum=countChecksum(live);
    event.kind=6;event.correctionEpoch=91;
    assert(original.append(event,live)==JournalAppend::Durable);
    const auto through=original.sequence();
    assert(original.availableSlots()==1049);
    for(int interrupted: {-1,0,1,64,127,128,129,255}) {
        auto flash=base;JournalStore<Flash> journal(flash);assert(journal.open(true));
        flash.eraseBudget=interrupted;
        const auto done=car_dec4::release(journal,live,through,1,[]{});
        if(interrupted>=0){
            assert(!done);flash.eraseBudget=-1;
            assert(journal.open(true));
            assert(car_dec4::release(journal,live,through,1,[]{}));
        }else assert(done);
        assert(journal.open(true) && journal.availableSlots()==3249);
        assert(journal.correctionNonce()==91 && !memcmp(journal.snapshot(),&live,sizeof(live)));
        event.kind=3;auto next=live;++next.sequence;++next.daily;++next.hourly[8];next.checksum=countChecksum(next);
        assert(journal.append(event,next)==JournalAppend::Durable);
        auto before=flash.bytes;
        assert(car_dec4::release(journal,next,through,1,[]{}));
        assert(journal.availableSlots()==3248 && before==flash.bytes);
    }
    const auto before=base.bytes;
    assert(!car_dec4::release(original,closed,through,1,[]{}));
    assert(!car_dec4::release(original,live,through+1,1,[]{}));
    original.carryPending(1);
    assert(!car_dec4::release(original,live,through,1,[]{}));
    assert(base.bytes==before);
}
