"""Exercise the actual Car exception with a two-bank flash and inherited pending count."""
from pathlib import Path
import subprocess, tempfile, unittest

ROOT = Path(__file__).resolve().parents[1]

class CarImage(unittest.TestCase):
    def test_release(self):
        s=(ROOT/'src/services/TrafficJournal.cpp').read_text()
        harness=(ROOT/'tests/clean_night_fixture.inc').read_text().split('int main(int argc')[0]
        harness=harness.replace('return "GC";','return "CC";').replace('day() const{return 4;', 'day() const{return 18;')
        harness=harness.replace('POLICY_SOURCE', s[s.index('namespace {\ntraffic::CleanNightReceipt'):s.index('void initializeTrafficJournal()')])
        harness=harness.replace('int carImageState(){return -1;}', 'int image=0; int carImageState(){return image;}').replace('WORKER_SOURCE',s[s.index('bool verifyMixedPatrolBank('):s.index('void serviceTrafficJournal(')])
        harness+=r"""
int main(int argc,char**argv){
    assert(argc==2);String mode=argv[1];
    assert(journal.open(true));sdMonitorArmed=true;
    minute=currentTimeMinute=810;session.floor=15;session.date=20261127;
    journal.carryPending(1);
    for(unsigned i=1;i<=7*journalSlots+1731;++i){
        if(i>2*journalSlots && (i-1)%journalSlots==0){
            unsigned b=((i-1)/journalSlots)%2;
            while(!journal.releaseCleanBankStep(b,1,i-1)){}
        }
        add(10896,20261218,3);
    }
    reopen();clean.incident=1709680824;clean.first=10000;clean.through=12144;
    clean.affectedThrough=journal.sequence();strcpy(clean.reason,"WRITE_VERIFY_FAIL");
    assert(saveSDGuard());const auto before=flash.eraseBytes;
    if(mode=="late") minute=currentTimeMinute=990;
    if(mode=="other") ++clean.incident;
    drive(2);assert(clean.incident && flash.eraseBytes==before);
    if(mode=="new") add(10896,20261218,3);
    if(mode=="probe") noteStorageIncident("WRITE_VERIFY_FAIL");
    if(mode=="nvs") nvsOK=false;
    if(mode=="sd") persistOK=false;
    image=mode=="bad"?-1:1;
    drive(600);
    if(mode!="ok"){assert(clean.incident && flash.eraseBytes==before);return 0;}
    assert(!clean.incident && !archiveWorker.copies);
    reopen();assert(journal.availableSlots()==3249 && journal.pendingCount()==1);
    assert(journal.snapshot()->show==13246 && journal.snapshot()->daily==10896);
}
"""
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)
            (p/'test.cpp').write_text(harness)
            subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I'+str(ROOT/'include'),'-I'+str(ROOT/'tests'), str(p/'test.cpp'),'-o',str(p/'test')],check=True)
            for mode in ('ok','late','other','new','probe','bad','nvs','sd'):
                subprocess.run([str(p/'test'),mode],check=True,timeout=10)
