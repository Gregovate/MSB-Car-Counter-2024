"""Replay GPIO, queue, and socket faults through production Car services."""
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
static void edgeAt(unsigned at, unsigned gpio) {
    ticks=at;
    GPIO.in1.val=gpio; // GPIO33 A is bit 1, GPIO32 B is bit 0.
    captureEdge(nullptr);
}
static void send(unsigned n=1) {
    for(unsigned i=0;i<n;++i)publishCurrentBeamLevels(false);
}
static void contains(const char* part) {
    assert(mqtt_client.snapshots.back().find(part)!=std::string::npos);
}
int main(){
    auto& values=mqtt_client.reports;
    auto& frames=mqtt_client.snapshots;
    initializeBeamCapture(33,32);
    // Boot before the live task, already occupied. Snapshot comes from the
    // hardware, not the clear detector defaults or the seeded capture.
    GPIO.in1.val=2;
    send();
    assert(values.empty());
    publishCurrentBeamLevels(true);
    assert((values==std::vector<int>{1,2}));
    contains("\"bootId\":424242,\"seq\":1,");
    contains("\"source\":\"sync\",\"skippedSlots\":0");
    GPIO.in1.val=0;
    send(); // No interrupt. Share this readback with both detector readers.
    contains("\"source\":\"readback\"");
    contains("\"readbacks\":1");
    assert(values.back()==0 && head==3 && (edges[2].levels & readback));
    send();
    assert(frames.size()==2);
    startLivePassages({},{});
    // A 12 ms pulse must survive MQTT delay and remain invisible to the
    // 50 ms detector. An unchanged sample and a settings record emit nothing.
    edgeAt(1000,2);
    edgeAt(1002,2);
    captureWaitSetting(925);
    edgeAt(1012,0);
    ticks=3200;
    pollCarPins();
    presentCurrentPassage();
    drainLivePassages();
    contains("\"seq\":3,\"uptimeUs\":1000000,\"a\":1,\"b\":0");
    send(3);
    contains("\"seq\":4,\"uptimeUs\":1012000,\"a\":0,\"b\":0");
    assert((values==std::vector<int>{1,2,0,1,0}));
    assert(!live.active() && !dated.active() && totalDailyCars==117 && writes==0);

    // A simultaneous pair is a single captured sample. Fail B, then fail
    // metadata. Do not write A twice, lose B, or overtake a retry.
    values.clear();
    edgeAt(4000,3);
    edgeAt(4100,0);
    mqtt_client.failNext=2;
    send();assert((values==std::vector<int>{1}) && frames.size()==4);
    mqtt_client.failNext=2;
    send();assert((values==std::vector<int>{1,3}) && frames.size()==4);
    send();contains("\"seq\":5,\"uptimeUs\":4000000");
    send();contains("\"seq\":6,\"uptimeUs\":4100000");
    assert((values==std::vector<int>{1,3,0,2}));
    // A reconnect replaces a partially sent sample with the actual pair.
    edgeAt(4200,2);
    mqtt_client.failNext=1;
    send();
    connected=false; send();
    edgeAt(4300,0);edgeAt(4400,1);
    connected=true;
    values.clear();
    send();assert(values.empty());
    publishCurrentBeamLevels(true);
    assert((values==std::vector<int>{0,3}));
    contains("\"seq\":8,"); // The incomplete sequence 7 was never confirmed.
    contains("\"source\":\"sync\",\"skippedSlots\":2");
    // Skip stale time epochs. Then cross a low-32-bit microsecond wrap
    // during normal service and verify both full timestamps.
    edgeAt(4100000,0);send();
    contains("\"source\":\"gap\",\"skippedSlots\":3");
    edgeAt(4294960,2);edgeAt(4294970,0);
    send();contains("\"uptimeUs\":4294960000,");
    send();contains("\"uptimeUs\":4294970000,");
    // Only the telemetry cursor lags by more than the ring capacity.
    // Keep the real detector readers current. Its separate health remains OK.
    serviceBeamCapture(50,[](uint32_t,bool,bool){});
    servicePresentationCapture(50,[](uint32_t,bool,bool){});
    const auto prior=beamCaptureDropped();
    for(unsigned i=0;i<2049;++i){
        edgeAt(4300000+i,(i&1)?0:2);
        serviceBeamCapture(50,[](uint32_t,bool,bool){});
        servicePresentationCapture(50,[](uint32_t,bool,bool){});
    }
    values.clear();
    send();
    assert((values==std::vector<int>{1,2}));
    contains("\"source\":\"gap\",\"skippedSlots\":2052");
    assert(beamCaptureDropped()==prior);
    edgeAt(4310000,0);send();
    contains("\"source\":\"edge\"");
    assert(values.back()==0);
}
"""


class RawBeamReporting(unittest.TestCase):
    def test_capture_and_delivery(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            for sub in ('traffic','driver','soc'):
                (work / sub).mkdir()
            for name in ('driver/gpio.h','soc/gpio_struct.h','esp_intr_alloc.h',
                         'esp_timer.h','esp_system.h'):
                (work / name).touch()
            (work / 'traffic/Firmware.h').write_text(HOST_STUBS,encoding='utf-8')
            includes = ''.join('#include "' + (ROOT/'src/services'/name).as_posix() + '"\n'
                               for name in ('BeamCapture.cpp','LivePassage.cpp'))
            exe = work / 'raw.exe'
            subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror',
                            '-I',str(work),'-I',str(ROOT/'include'),'-x','c++','-',
                            '-o',str(exe)],input=includes+HARNESS,text=True,check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
