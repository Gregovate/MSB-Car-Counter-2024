"""Exercise the production scheduler with the existing flash/archive fixtures."""
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class NightlyJournal(unittest.TestCase):
    def test_window_and_interrupted_reclamation(self):
        service = (ROOT / 'src/services/TrafficJournal.cpp').read_text()
        method = re.search(r'void serviceTrafficJournal\([^)]*\).*?^}', service, re.S | re.M)[0]
        fixture = r"""
#define main journal_store_tests
#include "journal_store_test.cpp"
class String;
#include "traffic/TrafficJournal.h"
#undef main
Flash flash; traffic::JournalStore<Flash> journal(flash); Archive sd;
namespace fs { struct SDFS {}; } fs::SDFS SD;
namespace traffic { template<class F> struct SdJournalArchive {
    SdJournalArchive(F&,int,const char*,unsigned){}
    bool storeVerified(const JournalRecord& r){return sd.storeVerified(r);}
    bool isVerified(const JournalRecord& r){return sd.isVerified(r);}
}; }
unsigned currentTimeMinute=0,minute=0,ticks=0,lastArchiveMs=0,archivedThrough=0,bootId=1;
bool opened=true,rtcReady=true,sdAvailable=true;
const char *archiveHealth="",*health="";
struct DateTime {
    bool isValid(){return true;} int hour(){return ::minute/60;} int minute(){return ::minute%60;} int year(){return 2026;}
    int month(){return 12;} int day(){return 3;} unsigned unixtime(){return 1796277600;}
};
struct { bool lostPower(){return false;} DateTime now(){return {};} } rtc;
struct {unsigned floor=0;} session;
const char* storeHealth(){return "OK";} bool productionBlocked(){return false;}
int recordingYear(){return 2026;} bool countsReady(){return true;}
const char* root(){return "GC";} unsigned millis(){return ticks+=101;}
METHOD
int main(){
    assert(journal.open(true)); traffic::JournalEvent e{};e.kind=1;
    for(unsigned n=1;n<=1250;++n)assert(journal.append(e,counts(n))==JournalAppend::Durable);
    currentTimeMinute=minute=1439;serviceTrafficJournal();assert(sd.files.empty());
    currentTimeMinute=minute=0;rtcReady=false;serviceTrafficJournal();assert(sd.files.empty());
    rtcReady=true;for(unsigned i=0;i<1250;++i)serviceTrafficJournal();
    assert(sd.files.size()==1250);serviceTrafficJournal();serviceTrafficJournal();
    serviceTrafficJournal(); // First verification slice.
    currentTimeMinute=359;minute=360;auto before=flash.bytes;
    for(unsigned i=0;i<1300;++i)serviceTrafficJournal();
    assert(before==flash.bytes && journal.availableSlots()<3249);
    currentTimeMinute=minute=0;
    for(unsigned i=0;i<1300;++i)serviceTrafficJournal();
    assert(journal.availableSlots()==3249 && journal.snapshot()->daily==1250);
}
"""
        with tempfile.TemporaryDirectory() as directory:
            src = Path(directory) / 'scheduler.cpp'
            src.write_text(fixture.replace('METHOD', method))
            exe = src.with_suffix('')
            subprocess.run(['g++', '-std=c++17', '-O2', '-Werror', '-Wall', '-Wextra',
                            '-I'+str(ROOT/'include'), '-I'+str(ROOT/'tests'),
                            str(src), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
