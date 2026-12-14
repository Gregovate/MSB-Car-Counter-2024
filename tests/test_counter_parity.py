"""Run identical physical traces and B-release oracles on both production paths.

Only the pin mapping, presentation task and persistence stub differ. Shared
file verification pins this test even when the other checkout is absent.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
GATE = (ROOT / 'include/traffic/MagneticDiagnostics.h').exists()

if GATE:
    if __package__:
        from .test_gate_passages import HOST_STUBS, gate_source
    else:
        from test_gate_passages import HOST_STUBS, gate_source
else:
    if __package__:
        from .test_live_passage import HOST_STUBS
    else:
        from test_live_passage import HOST_STUBS


HARNESS = r"""
#ifdef TEST_GATE
void beginCounter(unsigned wait) {
    initializeBeamCapture(32,33);
    applyOperatingDetector(60000,wait);
    startPresentationReader(carDetectMS);
}
void setDelay(unsigned wait){applyOperatingDetector(60000,wait);}
void drain(){detectCar();}
unsigned bits(bool a,bool b){return unsigned(a)+2U*b;}
#else
void beginCounter(unsigned wait) {
    waitDuration=wait;
    initializeBeamCapture(33,32);
    startLivePassages(traffic::PassagePolicy{});
}
void setDelay(unsigned wait){syncLiveDetectorSettings(wait,60000);}
void drain(){
    servicePresentationCapture(50,liveSample);
    presentCurrentPassage();
    drainLivePassages();
}
unsigned bits(bool a,bool b){return 2U*a+unsigned(b);}
#endif

void edge(uint32_t at,bool a,bool b,bool irq=true,bool service=true){
    ticks=at;
    uint32_t levels=bits(a,b);
    if(GPIO.in1.val!=levels){
        GPIO.in1.val=levels;
        if(irq) captureEdge(nullptr);
    }
    if(service) drain();
}
void after(uint32_t at){ticks=at;drain();}

int main(int argc,char**argv){
    assert(argc==2);
    const unsigned wait=std::stoul(argv[1]);
    const int initial=totalDailyCars;
    std::vector<uint32_t> expected;
    beginCounter(wait);
    publishCurrentBeamLevels(true);
    drain();
    // Each following A breaks 300 ms before X clears B. B clears for
    // 400 ms. Neither a stop nor a foreground stall changes the timestamp.
    uint32_t t=1000;
    for(bool service : {true,false}){
        for(int i=0;i<100;++i,t+=3000) {
            if(i==0) edge(t,true,false,true,service);
            edge(t+700,true,true,true,service);
            edge(t+2400,false,true,true,service);
            if(i==99) edge(t+2700,false,false,true,service);
            else {
                edge(t+3000,true,true,true,service);
                edge(t+3300,true,false,true,service);
            }
            expected.push_back(t+(i==99?2700:3300)+51);
        }
        after(t);
        assert(countedAt==expected);
        assert(totalDailyCars==initial+int(expected.size()));
        assert(!beamCaptureDropped());
        for(int i=0;i<420;++i) drain();
        t+=1000;
    }
    // No interrupt on the B release. The pin readback must close it once.
    // A 550 ms B block alone is too short for the old Gate B-hold rule.
    edge(t,true,false);edge(t+1300,true,true);edge(t+1550,false,true);
    edge(t+1850,false,false,false);after(t+1910);
    expected.push_back(t+1901);
    assert(countedAt==expected);
    assert(mqtt_client.snapshots.back().find("\"source\":\"readback\"")!=std::string::npos);
    t+=3000;
    // Fast, short vehicle. Same trace on both counters. With 3 ft spacing
    // A to B takes 175 ms. B clears 850 ms after A, between the two setpoints.
    edge(t,true,false);edge(t+175,true,true);edge(t+675,false,true);
    edge(t+850,false,false);after(t+910);
    if(wait<850) expected.push_back(t+901);
    assert(countedAt==expected);
    t+=2000;
    // A single uninterrupted A cannot be spent twice across two B cycles.
    edge(t,true,false);edge(t+200,true,true);edge(t+1700,true,false);
    edge(t+2300,true,true);edge(t+3700,false,true);edge(t+4000,false,false);
    after(t+4060);expected.push_back(t+1751);assert(countedAt==expected);
    t+=5000;
    // A reverse pass cannot contribute an exit or entry.
    edge(t,false,true);edge(t+500,true,true);edge(t+1700,true,false);
    edge(t+2000,false,false);after(t+2060);assert(countedAt==expected);
    t+=3000;
    // B must still be blocked when the A timer expires. A B clear exactly
    // at the deadline fails. The next millisecond succeeds.
    for(unsigned age : {wait-1, wait, wait+1}){
        edge(t,true,false);edge(t+180,true,true);edge(t+360,false,true);
        edge(t+age,false,false);after(t+age+60);
        if(age>wait) expected.push_back(t+age+51);
        assert(countedAt==expected);
        t+=2000;
    }
    // Change settings after X starts but before Y's A. Deliver the whole
    // trace in one batch. Y keeps its own longer delay and is rejected.
    edge(t,true,false,true,false);edge(t+200,true,true,true,false);
    ticks=t+400;setDelay(3000);
    edge(t+1200,false,true,true,false);edge(t+1500,true,true,true,false);
    edge(t+1800,true,false,true,false);edge(t+2200,true,true,true,false);
    edge(t+3300,false,true,true,false);edge(t+3500,false,false,true,false);
    after(t+3600);expected.push_back(t+1851);assert(countedAt==expected);
    assert(totalDailyCars==initial+int(expected.size()) && !beamCaptureDropped());
    // Raw MQTT captures a short flicker that never becomes a qualified A.
    publishCurrentBeamLevels(true);
    mqtt_client.reports.clear();
    t+=5000;
    edge(t,true,false);edge(t+20,false,false);after(t+120);
    assert((mqtt_client.reports==std::vector<int>{1,0}));
    assert(countedAt==expected);

    // Deliberately lose a partial crossing. Keep the current B occupied
    // throughout the overrun. No old A may reappear when that B clears.
    t+=3000;setDelay(wait);
    edge(t,true,false);edge(t+400,true,true);after(t+1500);
    for(unsigned i=0;i<2100;++i) edge(t+1600+i,(i&1)!=0,true,true,false);
    after(t+3800);assert(beamCaptureDropped()>0);
    edge(t+4000,false,false);after(t+4100);assert(countedAt==expected);
    // After a known clear lane, the next complete crossing must count once.
    edge(t+4500,true,false);edge(t+4900,true,true);
    edge(t+5600,false,true);edge(t+5800,false,false);after(t+5900);
    expected.push_back(t+5851);assert(countedAt==expected);
    assert(totalDailyCars==initial+int(expected.size()));
}
"""


class CounterParity(unittest.TestCase):
    def test_firmware_matches_simulated_wiring_and_timers(self):
        config = (ROOT / 'include/traffic/DeviceConfig.h').read_text(encoding='utf-8')
        runtime = (ROOT / 'src/services/RuntimeState.cpp').read_text(encoding='utf-8')
        pins = [('beamAPin', 32), ('beamBPin', 33)] if GATE else [
            ('firstBeamPin', 33), ('secondBeamPin', 32)]
        for name, pin in pins:
            self.assertRegex(config, rf'#define {name} {pin}\b')
        self.assertRegex(runtime, r'debounceDelay\s*=\s*50;')
        self.assertRegex(runtime, r'minActivationDuration\s*=\s*100;')

    def test_identical_inputs(self):
        services = ROOT / 'src/services'
        header = HOST_STUBS
        program = '#include "' + (services / 'BeamCapture.cpp').as_posix() + '"\n'
        if GATE:
            program += '#define TEST_GATE\n' + gate_source()
        else:
            # Record the timestamp supplied to Car's existing accounting hook.
            header = header.replace('void consumeLiveSample(uint32_t,',
                                    'std::vector<uint32_t> countedAt;\nvoid consumeLiveSample(uint32_t at,')
            header = header.replace('++totalDailyCars;', 'countedAt.push_back(at);++totalDailyCars;')
            program += '#include "' + (services / 'LivePassage.cpp').as_posix() + '"\n'
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)
            for folder in ('traffic', 'driver', 'soc'):
                (p / folder).mkdir()
            for stub in ('driver/gpio.h', 'soc/gpio_struct.h', 'esp_intr_alloc.h',
                         'esp_timer.h', 'esp_system.h', 'traffic/MagneticDiagnostics.h'):
                (p / stub).touch()
            (p / 'traffic/Firmware.h').write_text(header, encoding='utf-8')
            exe = str(p / 'passages.exe')
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(p), '-I', str(ROOT/'include'), '-x', 'c++',
                            '-', '-o', exe], input=program + HARNESS, text=True, check=True)
            for wait in (500, 750, 925, 950, 1000):
                with self.subTest(delay=wait):
                    subprocess.run([exe, str(wait)], check=True)
