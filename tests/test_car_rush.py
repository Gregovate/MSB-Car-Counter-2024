"""Exercise the Car pin task and its delayed accounting mirror with split approaches."""
from pathlib import Path
import subprocess
import tempfile
import unittest

if __package__:
    from .test_live_passage import HOST_STUBS
else:
    from test_live_passage import HOST_STUBS

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r"""
int main(){
    initializeBeamCapture(33,32);
    waitDuration=950;
    startLivePassages({},{});
    // Keep MQTT and SD completely out of the physical sample loop. Check
    // the lamp/OLED before allowing the accounting cursor to catch up.
    auto run=[](bool a,bool b,unsigned ms) {
        GPIO.in1.val=unsigned(a)*2+unsigned(b);
        for(unsigned i=0;i<ms;++i,++ticks){pollCarPins();presentCurrentPassage();}
    };
    auto settle=[&](int expected) {
        run(0,0,400);
        assert(shown==expected && !pins[0] && pins[1]);
        drainLivePassages();
        assert(totalDailyCars==expected && liveDisplayCount(totalDailyCars)==expected);
        assert(dated.phase==live.phase && dated.start==live.start && dated.aMs==live.aMs);
        assert(dated.followMs==live.followMs);
        assert(dated.bMs==live.bMs && dated.sawB==live.sawB);
        assert(dated.detectDelay==live.detectDelay && dated.resumedApproach==live.resumedApproach);
        assert(!strcmp(dated.reason,live.reason));
    };
    run(0,0,500);
    int expected=totalDailyCars;
    // Gate requires a valid approach, at most 100 ms clear and A back
    // while B is occupied. It uses elapsed time from the original A.
    for(unsigned lead : {99U,100U,333U})
    for(unsigned gap : {67U,100U,101U,200U})
    for(unsigned back : {1200U,1250U,1251U})
    for(unsigned hold : {650U,949U,950U,1033U}) {
        run(1,0,lead);run(0,0,gap);run(0,1,back-gap);
        run(1,1,hold);run(0,1,600);
        bool accept=lead>=100 && gap<=100;
        if(accept)++expected;
        settle(expected);
        if(accept)assert(dated.resumedApproach && dated.aMs==hold && dated.followMs==lead+gap);
    }
    // A and B alone, a released intervening B, a simultaneous restart and
    // a genuine B-first arrival after a full clear cannot borrow direction.
    run(1,0,550);run(0,0,100);run(0,1,1900);settle(expected);
    run(1,0,550);run(0,0,100);run(0,1,150);run(0,0,80);
    run(0,1,200);run(1,1,1500);settle(expected);
    run(1,0,550);run(0,0,100);run(1,1,180);run(0,1,100);run(1,1,1300);settle(expected);
    run(0,1,100);run(1,1,1300);run(1,0,500);settle(expected);
    // An A trip queued during a real count does not authorize gap recovery.
    run(1,0,400);run(1,1,1000);run(0,1,300);run(1,1,300);run(1,0,500);
    run(0,0,150);run(0,1,280);run(1,1,1500);settle(++expected);
    // One uninterrupted A remains spent after B releases.
    run(1,0,567);run(0,0,67);run(0,1,333);run(1,1,1700);
    run(1,0,630);run(1,1,3000);run(0,1,900);settle(++expected);

    // Cross the 32-bit millis boundary in the gap. Preserve sub-debounce
    // flicker, a delayed foreground and original direction/reporting times.
    ticks=UINT32_MAX-440U;refreshWindow();
    run(0,0,10);run(1,0,333);run(0,0,67);run(1,0,33);
    run(0,1,1000);run(1,1,1033);run(0,1,1667);settle(++expected);
    assert(dated.resumedApproach && dated.followMs==433 && dated.aMs==1033);
    assert(dated.last-dated.start==4133);
    // A gap between physical polls is carried to the corresponding scan.
    ticks+=80;
    run(1,0,100);drainLivePassages();assert(dated.slowPoll);
    run(0,0,100);drainLivePassages();assert(!dated.slowPoll);
}
"""


CAPTURED_STALL = r"""
int main(){
    initializeBeamCapture(33,32);waitDuration=950;startLivePassages({},{});
    pollCarPins(); // Seed a known clear lane.
    auto edge=[](unsigned t,bool a,bool b){ticks=t;GPIO.in1.val=unsigned(a)*2+unsigned(b);captureEdge(nullptr);};
    // Both complete vehicles pass while neither processing task can run.
    // GPIO is clear again when the task resumes: direct polling loses both.
    edge(1000,1,0);edge(1300,1,1);edge(3000,0,1);edge(3400,0,0);
    edge(5000,1,0);edge(5300,1,1);edge(7000,0,1);edge(7400,0,0);
    ticks=8000;pollCarPins();presentCurrentPassage();
    assert(shown==119 && totalDailyCars==117 && pins[1] && !pins[0]);
    drainLivePassages();assert(totalDailyCars==119 && !beamCaptureDropped());
    // Repeated drains cannot count or flash the old physical transitions.
    int beforeWrites=writes;
    for(unsigned i=0;i<10;i++){++ticks;pollCarPins();drainLivePassages();presentCurrentPassage();}
    assert(totalDailyCars==119 && writes==beforeWrites);
    // A complete clear gap is preserved even when all cars are processed later.
    edge(10000,1,0);edge(10400,1,1);edge(12000,0,1);edge(12400,0,0);
    edge(15000,1,0);edge(15400,1,1);edge(17000,0,1);edge(17400,0,0);
    ticks=18000;pollCarPins();presentCurrentPassage();drainLivePassages();
    assert(totalDailyCars==121 && shown==121 && !beamCaptureDropped());
    // Capture retains sub-debounce flicker without granting a new car.
    edge(19000,1,0);edge(19020,0,0);ticks=20000;pollCarPins();drainLivePassages();
    assert(totalDailyCars==121);
}
"""


class CarRush(unittest.TestCase):
    def test_real_task_and_delayed_accounting(self):
        self.run_harness(HARNESS)

    def test_complete_cars_survive_worker_and_accounting_stall(self):
        self.run_harness(CAPTURED_STALL)

    def run_harness(self, harness):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            for parent in ("driver", "soc", "traffic"):
                (p / parent).mkdir()
            for name in ("driver/gpio.h", "soc/gpio_struct.h", "esp_intr_alloc.h",
                         "esp_timer.h", "esp_system.h"):
                (p / name).touch()
            (p / "traffic/Firmware.h").write_text(HOST_STUBS, encoding="utf-8")
            units = "".join('#include "' + (ROOT / "src/services" / name).as_posix() + '"\n'
                            for name in ("BeamCapture.cpp", "LivePassage.cpp"))
            exe = p / "rush.exe"
            subprocess.run(["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror", "-I", str(p),
                            "-I", str(ROOT / "include"), "-x", "c++", "-", "-o", str(exe)],
                           input=units + harness, text=True, check=True)
            subprocess.run([exe], check=True)

    def test_dashboard_and_negative_controls(self):
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder) / "dashboard.exe"
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I",
                            str(ROOT / "include"), str(ROOT / "tests/replay_dec16_dashboard.cpp"),
                            "-o", str(exe)], check=True)
            output = subprocess.check_output([exe], text=True).split("Simulated delay 500")[0]
            # Keys are clip and offset because the counter stays at a missed number.
            rows = [line.split() for line in output.splitlines() if "-Car" in line and "complete" not in line]
            counts = {(r[0], r[2]): int(r[4]) for r in rows}
            self.assertTrue(counts)
            for line in output.splitlines():
                if "complete windows" in line:
                    fields=line.replace(",", "").split()
                    self.assertEqual(fields[7], fields[9])
                elif "-Car" in line or "later-Gate" in line:
                    self.assertEqual(line.split()[4],line.split()[5],line)


if __name__ == "__main__":
    unittest.main()
