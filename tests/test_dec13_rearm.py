"""Check ordinary timing against the archived loop and assert intended differences."""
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
#include "car_2025_reference.inc"
#include "traffic/PassagePolicy.h"

// Preserve the trigger for the .2 failure separately from a true second
// activation of A. These offsets are from the screen, not a GPIO capture.
static void checkPreviousBuild(){
    traffic::BeamTimeline inputs;
    traffic::PassagePolicy prior;
    unsigned counts=0,held=0;
    auto sample=[&](uint32_t time,bool a,bool b){
        prior.update(a,b,time,100,950);
        if(prior.finished && prior.accepted) ++counts;
        if(prior.finished && !strcmp(prior.reason,"A_ALREADY_USED")) ++held;
    };
    inputs.edge(0,0,0,50,sample);
    inputs.edge(1000,1,0,50,sample);
    inputs.edge(1600,1,1,50,sample);
    inputs.edge(4733,1,0,50,sample);
    inputs.edge(11033,1,1,50,sample);
    inputs.edge(12900,0,1,50,sample);
    inputs.edge(13100,0,0,50,sample);
    inputs.finish(14000,50,sample);
    assert(counts==1 && held==1);
}
int main(){
    checkPreviousBuild();
    // Returning from a scheduling pause must not accept a new, unconfirmed
    // level immediately. Validate cancellation and timer wrap as well.
    traffic::CarPins sampled;
    sampled.read(false,false,0,50);
    sampled.read(true,true,4200,50);
    sampled.read(true,true,4249,50);
    assert(!sampled.a && !sampled.b);
    sampled.read(false,true,4250,50);assert(!sampled.a && sampled.b);
    sampled.read(true,false,UINT32_MAX-24U,50);
    sampled.read(true,false,24,50);assert(!sampled.a && sampled.b);
    sampled.read(true,false,25,50);assert(sampled.a && !sampled.b);
    initializeBeamCapture(33,32);
    waitDuration=950;
    startLivePassages({},{});
    // No interrupts at all. Both loops see only the instantaneous pins.
    bool compare=true;
    auto run=[&](bool a,bool b,unsigned duration){
        GPIO.in1.val=2U*a+b;
        original::pins[1]=a; original::pins[2]=b;
        for(unsigned i=0;i<duration;++i,++ticks){
            original::t=ticks;
            original::detectCar();
            pollCarPins();presentCurrentPassage();drainLivePassages();
            assert(live.a==original::firstBeamState && live.b==original::secondBeamState);
            assert(totalDailyCars==shown);
            assert(live.phase==dated.phase && live.start==dated.start);
            assert(live.secondA==dated.secondA);
            if(live.finished){
                assert(dated.finished && live.accepted==dated.accepted);
                assert(live.aMs==dated.aMs && live.bMs==dated.bMs);
                assert(live.bGapMs==dated.bGapMs && live.followMs==dated.followMs);
                assert(!strcmp(live.reason,dated.reason));
                if(live.accepted){
                    assert(live.aMs>=live.detectDelay && live.aMs>=live.beamMinimum);
                    assert(live.followMs>0 && live.sawB);
                }
            }
            assert(pins[0]==int(live.qualified) && pins[1]!=pins[0]);
            if(compare){
                assert(int(live.phase)==int(original::currentCarDetectState));
                assert(int(original::counted)+117==totalDailyCars);
                assert(pins[0]==int(original::carPresentFlag));
                if(live.active()) assert(live.start==original::firstBeamTripTime);
            }
        }
    };
    run(0,0,500);
    int before=shown;
    // No second B clear, no second count. Neither A nor the alarm ends X.
    before=shown;
    run(1,0,1300);run(1,1,62000);run(0,1,1500);
    assert(pins[0] && shown==before);
    run(0,0,500);assert(shown==before+1);
    before=shown;
    run(0,1,61000);run(0,0,200);run(1,0,61000);run(0,0,200);
    assert(shown==before);
    // Keep the archived loop running as a control. Repeated B releases
    // and B-first arrivals are deliberate differences starting Dec 16.
    compare=false;
    unsigned legacy=original::counted;
    for(unsigned gap : {1,35,50,51,120,350}){
        before=shown;
        run(1,0,700);run(1,1,2700);
        run(1,0,gap);run(1,1,1200);run(0,1,1000);run(0,0,200);
        assert(shown==before+1);
        legacy+=(gap>50?2:1);assert(original::counted==legacy);
    }
    before=shown;run(0,1,350);run(1,1,1100);run(1,0,200);run(0,0,500);
    ++legacy;
    assert(shown==before && original::counted==legacy);
    // Entry 63 screen reconstruction with NO debounced A gap.
    before=shown;
    run(1,0,600);run(1,1,3133);run(1,0,6300);run(1,1,1867);
    run(0,1,200);run(0,0,300);
    assert(shown==before+1 && original::counted==legacy+2);
    // Independent oracle for 1500 isolated crossings. Inputs of 50 ms
    // or less are never seen by the debounce stage on a 1 ms clock.
    uint32_t seed=4124;
    for(unsigned wait : {500,750,925,950,1000}){
        syncLiveDetectorSettings(wait,60000);original::waitDuration=wait;
        for(int i=0;i<300;++i){
            seed=1664525U*seed+1013904223U;
            const unsigned lead=seed%1600,both=(seed>>8)%1050,tail=(seed>>16)%1200;
            before=shown;
            run(1,0,lead);run(1,1,both);run(0,1,tail);run(0,0,160);
            const bool valid=lead>0 && both>0 && both+tail>50 &&
                             lead+both>=wait && lead+both+tail>wait;
            assert(shown==before+int(valid));
        }
        run(0,0,2000);
    }
    syncLiveDetectorSettings(950,60000);original::waitDuration=950;
    // X leaves A. A goes high a SECOND time for Y, with X still on B.
    // Only an observed A gap creates that second clock.
    for(unsigned clear : {550,200,51,50,49,33,0}){
        before=shown;
        run(1,0,600);run(1,1,2400);run(0,1,clear);
        assert(live.a==(clear<=50));
        const unsigned yStart=ticks+50;
        run(1,1,1400);assert(shown==before && pins[0]);
        const unsigned xRelease=ticks;
        run(1,0,300);assert(shown==before+1 && pins[1]);
        assert(original::firstBeamTripTime==xRelease+52);
        if(clear>50) assert(live.active() && live.start==yStart);
        else assert(!live.active());
        run(1,1,1200);run(0,1,600);run(0,0,500);
        assert(shown==before+1+int(clear>50));
    }
    // Y clears B only 400 ms after X. 1400 ms at A before the first
    // B release must count toward Y's qualification. X cannot count Y.
    before=shown;
    const unsigned old=original::counted;
    run(1,0,500);run(1,1,1000);run(0,1,700);run(1,1,1400);
    assert(shown==before && pins[0]);
    run(1,0,100);assert(shown==before+1 && pins[1]);
    run(1,1,200);assert(shown==before+1 && pins[0]);
    run(0,1,100);run(0,0,500);
    assert(shown==before+2 && original::counted==old+1);
    assert(dated.followMs==1500 && dated.detectDelay==950);
    // A long wait by X cannot qualify a fast Y. Check both sides
    // of the deadline, including a second A rise exactly at X's B clear.
    for(unsigned lead : {0,100,600}){
        for(unsigned age : {949,950,951}){
            before=shown;
            run(1,0,500);run(1,1,1200);run(0,1,900);run(1,1,lead);
            run(1,0,120);run(1,1,age-lead-120);run(0,1,100);run(0,0,400);
            assert(shown==before+1+int(age>=950));
        }
    }
    // Y trips A on the very scan that posts X. It must keep that time.
    before=shown;
    run(1,0,600);run(1,1,900);run(0,1,600);run(0,0,1);
    const unsigned simultaneous=ticks+50;
    run(1,0,200);assert(live.start==simultaneous && shown==before+1);
    run(1,1,750);run(0,1,101);run(0,0,200);
    assert(shown==before+2);
    // Unqualified X leaves B early. Y cannot inherit X's elapsed time.
    before=shown;
    run(1,0,150);run(1,1,350);run(0,1,150);run(1,1,100);
    run(1,0,150);run(1,1,300);run(0,1,100);run(0,0,300);
    assert(shown==before);
    // No direction can be inferred from a simultaneous start. A cannot
    // remain spent across a complete clear and a new, ordered approach.
    before=shown;
    run(1,1,4000);run(1,0,1700);run(1,1,1000);run(0,0,500);
    assert(shown==before);
    run(1,0,500);run(1,1,500);run(0,1,100);run(0,0,500);
    assert(shown==before+1);

    // Dec 15 entries 37/38. Two possible raw traces produce exactly the
    // same old CSV durations. Only the time of A's first fall differs.
    for(unsigned fall : {820,955}){
        before=shown;
        run(1,0,576);run(1,1,fall-576);run(0,1,1017-fall);
        run(1,1,153);run(1,0,51);
        // A rejection posts at the release. An acceptance posts one scan later.
        assert(dated.aMs==fall && dated.followMs==576 && shown==before);
        if(fall<950) assert(!strcmp(dated.reason,"A_CLEAR_BEFORE_DELAY"));
        run(1,0,1);
        assert(shown==before+int(fall>=950));
        if(fall>=950) assert(dated.last-dated.start==1171);
        run(1,1,1878);run(0,1,465);run(0,0,435);
        assert(shown==before+1 && dated.followMs==205);
        if(fall>=950){
            assert(!strcmp(dated.reason,"B_REBREAK_TOO_SOON") && dated.bGapMs==52);
        } else assert(dated.last-dated.start==2549);
    }

    // The gap rule uses B release, not the following count scan. A
    // consumed HIGH must also remain eligible for the stuck-beam alarm.
    for(unsigned gap : {51,52,99,100,101}){
        before=shown;
        run(1,0,500);run(1,1,600);run(0,1,100);run(1,1,500);
        run(1,0,gap);run(1,1,1500);run(0,1,100);run(0,0,300);
        assert(shown==before+1+int(gap>=100) && dated.bGapMs==gap);
    }
    before=shown;
    run(1,0,500);run(1,1,600);run(1,0,60100);
    assert(!live.active() && live.blocked(ticks,60000) && alarmSent);
    run(1,1,2000);run(0,0,500);
    assert(shown==before+1 && !alarmSent);

    // A clears at 600 ms, then returns during B. Neither segment earns
    // the other one's time. Without a fresh B cycle there is no count.
    before=shown;
    run(1,0,250);run(1,1,350);run(0,1,100);run(1,1,650);
    run(0,1,700);run(0,0,200);
    assert(shown==before && dated.aMs==600);

    // Wrap the 32-bit millisecond clock between the second A and first B clear.
    ticks=UINT32_MAX-2600U;refreshWindow();
    run(0,0,100);run(1,0,600);run(1,1,1000);run(0,1,600);run(1,1,1300);
    run(1,0,150);run(1,1,200);run(0,1,150);run(0,0,500);
    assert(shown==before+2);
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
                            '-I', str(p), '-I', str(ROOT / 'include'), '-I', str(ROOT / 'tests'), '-x', 'c++', '-',
                            '-o', str(exe)], input=includes+HARNESS, text=True, check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
