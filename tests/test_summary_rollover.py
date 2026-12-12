"""Run both midnight arrival orders through the production clean-close decision."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SummaryRollover(unittest.TestCase):
    def test_settings_and_close(self):
        # Keep production guard logic in the test, including card readback and
        # the kind-8 close checkpoint. Use the callback from this checkout.
        journal = (ROOT / 'src/services/TrafficJournal.cpp').read_text(encoding='utf-8')
        guard = journal[journal.index('namespace {\ntraffic::CleanNightReceipt'):
                        journal.index('bool acknowledgeStorageRecovery(')]
        checkpoint = journal[journal.index('bool commitClosingCheckpoint()'):
                             journal.index('void setupOccupancyRoutes()')]
        mqtt = (ROOT / 'src/services/MqttService.cpp').read_text(encoding='utf-8')
        start = mqtt.index('void callback(')
        callback = mqtt[start:mqtt.index('\n}', start) + 2]
        fixture = (ROOT / 'tests/summary_rollover_fixture.inc').read_text(encoding='utf-8')
        fixture = fixture.replace('MQTT_SOURCE', callback)
        config = (ROOT / 'include/traffic/DeviceConfig.h').read_text(encoding='utf-8')
        fixture = fixture.replace('HAS_ANCHOR', 'true' if '"espGateCounter"' in config else 'false')
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / 'rollover.cpp'
            exe = Path(tmp) / 'rollover'
            source.write_text(fixture.replace('JOURNAL_SOURCE', guard + checkpoint), encoding='utf-8')
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I' + str(ROOT / 'tests/count_stubs'), '-I' + str(ROOT / 'tests'),
                            '-I' + str(ROOT / 'include'), str(source), '-o', str(exe)], check=True)
            for device in ('Car', 'Gate'):
                for case in ('counts-first', 'settings-first', 'early', 'retained',
                             'calendar', 'same-day', 'retry', 'wrong-date', 'pending',
                             'stale-proof', 'failed-first', 'failed-summary', 'failed-close',
                             'hourly-busy', 'hourly-missing', 'incomplete-counts',
                             'failed-hourly', 'corrupt-checkpoint', 'existing-hold',
                             'reboot', 'interrupted', 'sealed-reboot'):
                    with self.subTest(device=device, case=case):
                        subprocess.run([str(exe), device, case], check=True, timeout=15, cwd=tmp)


if __name__ == '__main__':
    unittest.main()
