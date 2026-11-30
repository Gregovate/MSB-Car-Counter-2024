"""Run the production CSV writer against the count-service filesystem double."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class DeferredHourlyCsv(unittest.TestCase):
    def test_event_during_write_and_failed_verification(self):
        harness = r"""
#define main count_service_scenarios
#define saveHourlyCounts stubHourlyCounts
#include "count_recovery_test.cpp"
#undef saveHourlyCounts
#undef main
bool productionCardRejected(){return false;}
bool recordingPathWritable(const String& path){
    return traffic::writablePath(path.c_str(),recordingYear(),false);
}
#include "../src/services/HourlyCsv.cpp"
int main(){
    legacy();assert(restoreCountState());
    const std::string path="/CC/2026/HourlyData.csv";
    std::string history="Date,Hours\r\n";
    for(unsigned i=0;i<500;i++)history+=row("2026-10-01",16,i);
    disk[path]=history+row("2026-11-04",16,40);
    hourlyCount[16]=41;
    saveHourlyCounts();
    assert(disk[path]==history+row("2026-11-04",16,40));
    serviceHourlyCsv();serviceHourlyCsv();
    assert(phase==Phase::Writing && original.position()<=256);
    // Another passage during the copy must survive as a later absolute update.
    hourlyCount[16]=42;saveHourlyCounts();
    while(phase!=Phase::Idle)serviceHourlyCsv();
    assert(disk[path]==history+row("2026-11-04",16,41));
    ticks+=5001;
    serviceHourlyCsv();
    while(phase==Phase::Writing)serviceHourlyCsv();
    disk[path+".pending"][20]^=1;
    while(phase!=Phase::Idle)serviceHourlyCsv();
    assert(disk[path]==history+row("2026-11-04",16,41));
    ticks+=5001;serviceHourlyCsv();
    while(phase!=Phase::Idle)serviceHourlyCsv();
    assert(disk[path]==history+row("2026-11-04",16,42));
}
"""
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "csv.cpp"
            source.write_text(harness)
            exe = Path(tmp) / "csv"
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            "-I"+str(ROOT/"tests/count_stubs"), "-I"+str(ROOT/"tests"),
                            "-I"+str(ROOT/"include"), str(source), "-o", str(exe)], check=True)
            subprocess.run([exe], check=True)
