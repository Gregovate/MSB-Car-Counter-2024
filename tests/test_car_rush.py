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
        assert(dated.holdStart==live.holdStart && dated.followMs==live.followMs);
        assert(dated.bMs==live.bMs && dated.sawB==live.sawB);
        assert(dated.detectDelay==live.detectDelay && dated.resumed==live.resumed);
        assert(!strcmp(dated.reason,live.reason));
    };
    run(0,0,500);
    int expected=totalDailyCars;
    // Window 54 includes a second B pulse. The initial 567 ms must not
    // advance qualification. Later settings cannot shorten this approach.
    run(1,0,567);run(0,0,67);run(0,1,333);
    syncLiveDetectorSettings(500,60000);
    run(1,1,300);run(1,0,300);run(1,1,400);
    assert(live.resumed && !pins[0] && live.detectDelay==950);
    run(1,1,1);assert(pins[0]);
    run(1,1,1166);run(0,1,1433);
    settle(++expected);
    assert(dated.followMs==634 && dated.aMs==2167 && dated.bMs==3633);
    syncLiveDetectorSettings(950,60000);

    // Compare both sides of all four limits using actual filtered GPIO.
    // When A falls at the deadline, B is still present. No summing A pulses.
    for(unsigned lead : {99U,100U,333U})
    for(unsigned gap : {67U,200U,250U,251U})
    for(unsigned back : {1200U,1250U,1251U})
    for(unsigned hold : {650U,949U,950U,1033U}) {
        run(1,0,lead);run(0,0,gap);run(0,1,back-gap);
        run(1,1,hold);run(0,1,600);
        bool accept=lead>=100 && gap<=250 && back<=1250 && hold>=950;
        if(accept)++expected;
        settle(expected);
        if(accept)assert(dated.resumed && dated.aMs==hold && dated.followMs==lead+gap);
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
    run(0,0,10);run(1,0,333);run(0,0,67);run(1,0,33);run(0,0,100);
    run(0,1,1000);run(1,1,1033);run(0,1,1667);settle(++expected);
    assert(dated.resumed && dated.followMs==533 && dated.aMs==1033);
    assert(dated.last-dated.start==4234);
    // A gap between physical polls is carried to the corresponding scan.
    ticks+=80;
    run(1,0,100);drainLivePassages();assert(dated.slowPoll);
    run(0,0,100);drainLivePassages();assert(!dated.slowPoll);
}
"""


class CarRush(unittest.TestCase):
    def test_real_task_and_delayed_accounting(self):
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
                           input=units + HARNESS, text=True, check=True)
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
            for clip, time in (("early-Car", "298.87"), ("later-Car", "265.33"),
                               ("later-Car", "175.60")):
                self.assertEqual(counts[clip, time], 1)
            self.assertIn("26 complete windows, shown 25, Car 26", output)
            self.assertIn("23 complete windows, shown 20, Car 23", output)
            self.assertIn("20 complete windows, shown 20, Car 20, Gate 20", output)


if __name__ == "__main__":
    unittest.main()
