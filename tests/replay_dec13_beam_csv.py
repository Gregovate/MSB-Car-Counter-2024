"""Separate delivery and decision checks using the archived December 13 report."""
from pathlib import Path
import sys,subprocess,json, tempfile, csv
from datetime import datetime
# Run outside the normal suite. The operator supplies the archived CSV
# so that no park records or personal Drive links are needed in Git.
import argparse
import hashlib
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('csv',type=Path,help='BeamStatesCarCounter-26-12-13-Show.csv')
source=parser.parse_args().csv
if hashlib.sha256(source.read_bytes()).hexdigest()!='7eb94e76e9a3826426a89ca084e73dd080db90df6340e9de7cbfb07ea455251a':
    parser.error('Expected the original December 13 beam export.')
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tests'))
from test_live_passage import HOST_STUBS
with source.open(encoding='utf-8-sig',newline='') as f:
    # Preserve source order at identical timestamps. Both initial rows
    # describe clear pins, so seed them as a single baseline pair.
    states=sorted([(datetime.fromisoformat(r['last_changed'].replace('Z','+00:00')),
                    0 if 'beam_1' in r['entity_id'] else 1, int(r['state']))
                   for r in csv.DictReader(f)],key=lambda r:r[0])
assert len(states)==3583
first=states[0][0]
cases=[[int(round((t-first).total_seconds()*1000))+100,a,v] for t,a,v in states[2:]]
assert len(cases)==3581
harness=r"""
#include <iostream>
int main(){
 initializeBeamCapture(33,32);
 startLivePassages({},{});
 publishCurrentBeamLevels(true);
 unsigned at,beam,value,window=100;
 // Withhold publisher service in batches to exercise catch-up. Only
 // telemetry is under test here. No physical voltage is inferred.
 auto flush=[](){for(unsigned n=0;n<50;++n)publishCurrentBeamLevels(false);};
 while(std::cin>>at>>beam>>value){
   if(at-window>=3869){flush();window=at;}
   ticks=at;
   unsigned bit=beam?1:2;
   if(value)GPIO.in1.val|=bit;else GPIO.in1.val&=~bit;
   captureEdge(nullptr);
 }
 flush();
 for(int report:mqtt_client.reports)std::cout<<report;
 std::cout<<"\n";
 for(auto& frame:mqtt_client.snapshots)std::cout<<frame<<"\n";
}
"""
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)
    for sub in ('traffic','driver','soc'):
        (p / sub).mkdir()
    for name in ('driver/gpio.h','soc/gpio_struct.h','esp_intr_alloc.h','esp_timer.h','esp_system.h'):
        (p / name).touch()
    (p/'traffic/Firmware.h').write_text(HOST_STUBS)
    code=''.join('#include "'+(root/'src/services'/n).as_posix()+'"\n' for n in ['BeamCapture.cpp','LivePassage.cpp'])
    exe=p/'csvreplay.exe'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-I',str(p),'-I',str(root/'include'),'-x','c++','-','-o',str(exe)],input=code+harness,text=True,check=True)
    result=subprocess.check_output([exe],input=''.join(f'{t} {k} {v}\n' for t,k,v in cases),text=True).splitlines()
    assert result[0]=='02'+''.join(str(2*k+v) for t,k,v in cases)
    samples=list(map(json.loads,result[1:]))
    assert len(samples)==3582 and samples[0]['source']=='sync'
    ab=[0,0]
    for i,(row,(t,k,v)) in enumerate(zip(samples[1:],cases),2):
        ab[k]=v
        assert [row['a'],row['b']]==ab
        assert row['seq']==i and row['uptimeUs']==t*1000 and row['source']=='edge' and row['skippedSlots']==row['readbacks']==0
    print('PASS 3581 changes in order + initial pair, all simulated timestamps, levels and sequences exact across wraps.')

    # The same CSV is already filtered. Feed it straight to PassagePolicy
    # for a second, independent check. These are decision times, not a
    # claim about GPIO levels or how many physical vehicles entered.
    # Reference: run the Car 2026.12.14.2 policy once per ms and retain
    # equal-time updates in CSV order. Compare the edge-only replay below
    # with those release times. Hash comma-separated millisecond offsets
    # from the first row (no newline). The 2025 level rule differs when A
    # never clears. See the incident report for the video comparison.
    reference={
        500:'234e466d9d27a26da024775e1c633d7db3c65e1478013bdc921452b07b0bd0a3',
        925:'34848912b6c28845a327392a1ac59b183eb326402a4c7aeddd37201643047ef8',
        950:'aa67deed97516edcd55fca9b4b549295e1b97aa3506e9f1aa17870aa9896c152',
    }
    decision=r"""
#include "traffic/PassagePolicy.h"
#include <iostream>
int main(){
    unsigned delay,at,beam,value;
    std::cin>>delay;
    bool pins[2]={false,false};
    traffic::PassagePolicy detector;
    detector.update(false,false,0,100,delay);
    while(std::cin>>at>>beam>>value){
        pins[beam]=value;
        detector.update(pins[0],pins[1],at,100,delay);
        if(detector.finished && detector.accepted)std::cout<<at<<"\n";
    }
}
"""
    replay=p/'decisions.exe'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-I',str(root/'include'),
                    '-x','c++','-','-o',str(replay)],input=decision,text=True,check=True)
    events=''.join(f'{t-100} {k} {v}\n' for t,k,v in cases)
    for delay,expected in reference.items():
        accepted=subprocess.check_output([replay],input=f'{delay}\n'+events,text=True).splitlines()
        digest=hashlib.sha256(','.join(accepted).encode()).hexdigest()
        assert digest==expected, (delay,len(accepted),digest)
        print(f'PASS {delay} ms, {len(accepted)} decisions match the 1 ms Car replay of reported states.')

    # Car's detector needs the intervening polls as well as the edges.
    # Feed the reported states directly, preserving equal-time CSV order.
    # Compare B release times, one scan before the Car accounting step.
    car_source=r"""
#include "traffic/LivePassage.h"
#include <iostream>
int main(){
    traffic::CarDetector car;
    bool pins[2]={};
    unsigned at,beam,value,last=0;
    auto sample=[&](unsigned t){
        car.update(pins[0],pins[1],t,100,950);
        if(car.phase==traffic::CarDetector::Detected)std::cout<<t<<"\n";
    };
    sample(0);
    while(std::cin>>at>>beam>>value){
        for(unsigned t=last+1;t<at;++t)sample(t);
        pins[beam]=value;
        sample(at);
        last=at;
    }
}
"""
    current=p/'car-release.exe'
    subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-I',str(root/'include'),
                    '-x','c++','-','-o',str(current)],input=car_source,text=True,check=True)
    releases=subprocess.check_output([current],input=events,text=True).splitlines()
    # The only added release in this export is 20:19:06.354 park time.
    # Verify all other times against 2026.12.16.2 at 434fd20, not just its total.
    assert releases.count('11946354')==1
    baseline=[t for t in releases if t!='11946354']
    assert hashlib.sha256(','.join(baseline).encode()).hexdigest()==(
        'aa0f38534c6597b283af80d6ca268015eed54ebeb2770927af7898dbc5c6adab')
    print(f'PASS Car 950 ms, retained {len(baseline)} prior releases and recovered one split approach.')
