"""Car forward rearming and missed-interrupt regression tests, no device or production writes.

A pair of crossings has the approximate B timings from 20:53. A timing,
reader delays and suppressed interrupts are controlled inputs. The trial
checks internal rearming independently of published changes and lamp state.
"""
if __package__:
    from .test_live_passage import HOST_STUBS
else:
    from test_live_passage import HOST_STUBS
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include <iostream>

// Exercise the exact production decision logic without any ISR, timeline,
// queue, MQTT, or hardware. All times below are milliseconds at the policy.
static void checkDecisionAlone(unsigned delay) {
    auto begin=[delay](){
        traffic::PassagePolicy p{};
        p.update(false,false,0,100,delay);
        p.update(true,false,100,100,delay);
        p.update(true,true,350,100,delay);
        p.update(true,true,100+delay-1,100,delay);
        assert(!p.qualified);
        p.update(true,true,100+delay,100,delay);
        assert(p.qualified && !p.completed);
        return p;
    };
    // A releases first. Qualification survives until B releases.
    auto normal=begin();
    normal.update(false,true,1500,100,delay);
    assert(normal.qualified && !normal.completed && !normal.finished);
    normal.update(false,false,1800,100,delay);
    assert(normal.finished && normal.accepted && !normal.active);
    normal.update(false,false,1801,100,delay);
    assert(!normal.finished && !normal.active);

    // Y blocks A while X is on B. After B clears the next sample
    // can be B rising. Y's timer must still date from A at 1300.
    auto pair=begin();
    pair.update(false,true,1200,100,delay);
    pair.update(true,true,1300,100,delay);
    pair.update(true,false,1500,100,delay);
    assert(pair.finished && pair.accepted && pair.rearmOnA());
    pair.update(true,true,7800,100,delay);
    assert(pair.start==1300 && pair.followMs==6500 && pair.qualified && pair.fromQueuedA);
    pair.update(false,true,8900,100,delay);
    pair.update(false,false,9100,100,delay);
    assert(pair.finished && pair.accepted && !pair.active && !pair.rearmOnA());

    // Compare elapsed time from A with actual uninterrupted time on A.
    traffic::PassagePolicy shortA{};
    shortA.update(false,false,0,100,delay);
    shortA.update(true,false,100,100,delay);
    shortA.update(true,true,350,100,delay);
    shortA.update(false,true,450,100,delay);
    assert(!shortA.qualified);
    shortA.update(false,true,100+delay,100,delay);
    assert(shortA.qualified && shortA.aMs==350);
    shortA.update(false,false,1800,100,delay);
    assert(shortA.accepted && shortA.finished);
    std::cout<<"Policy alone at "<<delay
             <<" ms: ordered 1, occupied A pair 2, short A accepted\n";
}

// These are HA receipt intervals relative to the first reported A block.
// Feed them straight to the policy. A second debounce pass would be wrong.
// The inputs demonstrate a possible decision, not the electrical pin history.
static void checkReportedExamples() {
    auto approach=[](){
        traffic::PassagePolicy p{};
        p.update(false,false,0,100,925);
        p.update(true,false,100,100,925);
        return p;
    };
    // #766 and the separate white crossover. HA recorded no fresh A.
    // This input cannot establish two vehicles under the new rule.
    auto car=approach();
    car.update(true,true,100+243,100,925);
    car.update(true,false,100+1670,100,925);
    assert(car.finished && car.accepted && !car.rearmOnA());
    car.update(true,true,100+7958,100,925);
    assert(!car.qualified && !car.fromQueuedA);
    car.update(true,false,100+9103,100,925);
    assert(!car.accepted && !car.rearmOnA());
    car.update(false,false,100+102129,100,925);
    assert(!car.accepted && !car.active);

    // #769. Two short B blocks can be joined by one long reported A block.
    auto walker=approach();
    walker.update(true,true,100+549,100,925);
    walker.update(true,false,100+890,100,925);
    assert(!walker.qualified && !walker.completed && walker.active);
    walker.update(true,true,100+36346,100,925);
    assert(walker.qualified && walker.followMs==549);
    walker.update(true,false,100+36575,100,925);
    assert(walker.finished && walker.accepted && !walker.rearmOnA());

    // #682 is a counterexample to treating HA timestamps as raw GPIO time.
    // HA implies 925 ms, the accepted SD row reports 929 ms. This strict
    // boundary test explains why the published history cannot be replayed
    // as a lossless hardware trace.
    for(unsigned pass : {925u,929u}) {
        auto edge=approach();
        edge.update(true,true,100+130,100,925);
        edge.update(false,true,100+782,100,925);
        edge.update(false,false,100+pass,100,925);
        assert(edge.finished && edge.accepted==(pass>925));
    }
    std::cout<<"HA interval controls: #766 one without A retrip, #769 one, #682 boundary verified\n";
}

int main() {
    checkReportedExamples();
    checkDecisionAlone(500);
    checkDecisionAlone(925);
    checkDecisionAlone(950);
    waitDuration=925;
    initializeBeamCapture(33,32);
    startLivePassages(traffic::PassagePolicy{});
    publishCurrentBeamLevels(true);
    unsigned start=1000;
    auto poll=[](){
        servicePresentationCapture(50,liveSample);
        presentCurrentPassage();
        drainLivePassages();
    };
    auto setPins=[](unsigned bits,bool deliver=true){
        GPIO.in1.val=bits;
        if(deliver) captureEdge(nullptr);
    };
    poll();
    // GPIO33 A = bit 1 and GPIO32 B = bit 0 in the simulated hardware.
    // Vary the first A release relative to the first B release. Even the
    // latest A release leaves over five seconds of clear lane.
    for(int mode=0;mode<4;++mode) {
        int pairs=0, hidden=0;
        for(int offset=-500;offset<=500;++offset) {
            const int before=totalDailyCars;
            mqtt_client.reports.clear();
            for(int t=0;t<=9250;++t){
                ticks=start+t;
                unsigned levels=(t<1672+offset || (t>=7600 && t<8800)?2:0)
                    | ((t>=244 && t<1672) || (t>=7960 && t<9105)?1:0);
                if(levels!=GPIO.in1.val) setPins(levels);
                // Simulate a foreground delay, then delays of both readers.
                // The GPIO handler remains active throughout.
                bool pause=t>=1100 && t<(mode==3?4969:7800);
                if(!pause || mode<2){
                    servicePresentationCapture(50,liveSample);
                    presentCurrentPassage();
                }
                if(!pause || mode==0) drainLivePassages();
                if(t==6000 && (mode==0 || mode==3)){
                    assert(!live.active && !dated.active && !live.a && !live.b);
                }
                if(t==6000 && mode==1) assert(!live.active && !live.a && !live.b);
            }
            assert(!live.active && !dated.active && !live.a && !live.b);
            assert(totalDailyCars==before+2 && shown==totalDailyCars);
            assert(!beamCaptureDropped());
            unsigned aClears=0;
            for(int edge:mqtt_client.reports) if(edge==0) ++aClears;
            if(aClears==1) ++hidden;
            assert(aClears==2); // Raw reporting retains the intermediate clear.
            ++pairs;
            start+=10000;
        }
        std::cout<<"mode "<<mode<<" pair tests with 2 counts: "<<pairs
                 <<", intermediate A clear absent in published changes: "<<hidden<<"\n";
    }
    // Same clear physical gap. Suppress just the A-release callback after
    // B has already cleared, then optionally resample the actual levels.
    for(int mode=0;mode<3;++mode){
        const int before=totalDailyCars;
        for(int t=0;t<=9250;++t){
            ticks=start+t;
            if(t==0) setPins(2);
            if(t==244) setPins(3);
            if(t==1672) setPins(2);
            if(t==2000) setPins(0,mode==0);
            if(t==3000 && mode==2) captureEdge(nullptr);
            if(t==7600) setPins(2);
            if(t==7960) setPins(3);
            if(t==8800) setPins(1);
            if(t==9105) setPins(0);
            poll();
            if(t==6000){
                assert(!GPIO.in1.val && !live.a && !dated.a);
                assert(!live.active && !dated.active);
            }
        }
        assert(totalDailyCars==before+2 && shown==before+2);
        assert(!beamCaptureDropped() && !live.active && !dated.active);
        std::cout<<"release control "<<mode<<" count "<<totalDailyCars-before<<"\n";
        start+=10000;
    }
    // GPIO polling alone must recover every stage, even with no MQTT.
    // Deliberately hold the foreground until both vehicles have passed.
    // Y reaches A before X clears B. After the B gap, there is no rising A.
    connected=false;
    for(int interrupts=0;interrupts<2;++interrupts){
        const int before=totalDailyCars;
        auto step=[&](unsigned t,unsigned bits){
            ticks=start+t;
            if(bits!=GPIO.in1.val)setPins(bits,interrupts!=0);
            servicePresentationCapture(50,liveSample);
            presentCurrentPassage();
            assert(totalDailyCars==before);
        };
        step(0,2);step(250,3);step(976,3);
        assert(pins[0] && !pins[1] && shown==before);
        step(1300,1);step(1400,3);step(1600,2);step(1650,2);
        assert(pins[0] && !pins[1] && shown==before);
        step(1651,2);assert(!pins[0] && pins[1] && shown==before+1);
        step(1850,3);step(2375,3);assert(!pins[0] && pins[1]);
        step(2376,3);assert(pins[0] && !pins[1]);
        step(2900,1);step(3000,1);assert(pins[0] && !pins[1]);
        step(3300,0);step(3351,0);assert(!pins[0] && pins[1] && shown==before+2);
        const int oldWrites=writes;
        drainLivePassages();presentCurrentPassage();
        assert(shown==before+2 && totalDailyCars==shown && writes==oldWrites);
        assert(!live.active && !dated.active && !beamCaptureDropped());
        start+=10000;
    }
    // A clear shorter than or equal to the existing debounce setting
    // cannot finish X. Just beyond that boundary it separates X and Y.
    for(unsigned gap : {12U,50U,51U,180U,5000U}){
        const int before=totalDailyCars;
        for(unsigned t=0;t<=gap+4100;++t){
            ticks=start+t;
            unsigned bits=(t<1100 || (t>=1300 && t<gap+3200) ? 2:0) |
                ((t>=250 && t<1500) || (t>=1500+gap && t<gap+3900) ? 1:0);
            if(bits!=GPIO.in1.val)setPins(bits);
            poll();
            if(t==1551)assert(totalDailyCars==before+(gap>50));
            if(t==gap+2700)assert(pins[0] && !pins[1]);
        }
        assert(totalDailyCars==before+1+(gap>50) && shown==totalDailyCars);
        assert(!pins[0] && pins[1] && !live.active && !dated.active);
        start+=gap+5000;
    }
    // X is stopped at B. The live task sees A clear and re-block solely
    // by reading the GPIO register. Both interrupts for A are missing.
    // Y waits longer than the configured delay without borrowing X's B.
    connected=true;
    publishCurrentBeamLevels(true);
    for(unsigned wait : {500U,925U,950U}) {
        const int initial=totalDailyCars;
        auto step=[&](unsigned t,unsigned bits,bool interrupt=true){
            ticks=start+t;
            if(bits!=GPIO.in1.val) setPins(bits,interrupt);
            poll();
        };
        captureWaitSetting(wait);
        step(0,2);step(250,3);step(1200,3);
        assert(pins[0] && !pins[1]);
        step(1300,1,false);
        assert(mqtt_client.snapshots.back().find("\"source\":\"readback\"")!=std::string::npos);
        step(1400,1);step(1500,3,false);
        assert(mqtt_client.snapshots.back().find("\"source\":\"readback\"")!=std::string::npos);
        step(1600,3);step(5000,3);
        assert(pins[0] && !pins[1] && shown==initial && totalDailyCars==initial);
        step(5100,2);step(5151,2);
        assert(!pins[0] && pins[1] && shown==initial+1 && totalDailyCars==initial+1);
        step(5280,3);step(5331,3);
        assert(pins[0] && !pins[1] && live.start==start+1551 && dated.start==live.start);
        assert(live.detectDelay==wait && live.followMs==3780);
        step(5400,1);step(5480,1);
        assert(pins[0] && shown==initial+1);
        step(5550,0);step(5601,0);
        assert(!pins[0] && pins[1] && shown==initial+2 && totalDailyCars==initial+2);
        start+=7000;
    }
    // A held alone after a completed vehicle cannot add cars on a timer.
    const int before=totalDailyCars;
    for(unsigned t=0;t<=64000;++t){
        ticks=start+t;
        if(t==0)setPins(2);
        if(t==250)setPins(3);
        if(t==1500)setPins(2);
        if(t==63000)setPins(0);
        poll();
        if(t==62000)assert(alarmSent && datedAlarm && !pins[0] && pins[1]);
    }
    assert(!live.active && !dated.active && totalDailyCars==before+1 && !beamCaptureDropped());
    std::cout<<"PASS: held A, consecutive B cycles, polling, debounce, stalled accounting and alarm\n";
}
"""


class CarRearmTest(unittest.TestCase):
    def test_pair(self):
        # Use the same host I/O shims as the project's live passage tests.
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)
            for sub in ('driver', 'soc', 'traffic'):
                (p / sub).mkdir()
            for stub in ('driver/gpio.h', 'soc/gpio_struct.h', 'esp_intr_alloc.h', 'esp_timer.h', 'esp_system.h'):
                (p / stub).touch()
            (p / 'traffic/Firmware.h').write_text(HOST_STUBS, encoding='utf-8')
            includes = ''.join('#include "' + (ROOT / 'src/services' / name).as_posix() + '"\n'
                               for name in ('BeamCapture.cpp', 'LivePassage.cpp'))
            exe = p / 'rearm.exe'
            subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-I', str(p), '-I', str(ROOT / 'include'), '-x', 'c++', '-',
                            '-o', str(exe)], input=includes+HARNESS, text=True, check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
