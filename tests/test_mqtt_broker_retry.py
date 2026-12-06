"""Drive the counter's production single-broker session through an outage and recovery."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class CounterBrokerRetry(unittest.TestCase):
    def test_recovery_without_counter_restart(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            for name in ('traffic/Firmware.h', 'freertos/FreeRTOS.h', 'freertos/task.h',
                         'traffic/JournalProvisioning.h', 'traffic/LivePassage.h'):
                stub = base / name
                stub.parent.mkdir(parents=True, exist_ok=True)
                stub.touch()
            mqtt = (ROOT / 'src/services/MqttService.cpp').read_text()
            start = mqtt.index('void publishHeartbeatAndCounts() {')
            end = mqtt.index('\n}', start) + 2
            (base / 'HeartbeatAndCounts.inc').write_text(mqtt[start:end])
            (base / 'esp_system.h').write_text('inline uint32_t esp_random() { return 0x12345678; }')
            # The deployment's private networks and credentials are unnecessary.
            (base / 'secrets.h').write_text(''.join(
                f'#define secret_ssid_AP_{i} "ap{i}"\n#define secret_pass_AP_{i} "test"\n'
                for i in range(1, 6)))
            exe = base / 'broker_retry'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I' + str(base), '-I' + str(ROOT / 'include'),
                            str(ROOT / 'tests/mqtt_broker_retry_test.cpp'), '-o', str(exe)],
                           check=True)
            scenarios = ['order', 'park', 'offline', 'allocation', 'silent', 'wrap', 'extended']
            if 'MQTT_SUB_CC_ENTER_TOTAL' in (ROOT / 'include/traffic/MqttTopics.h').read_text():
                scenarios.extend(['legacy', 'subscription'])
            for scenario in scenarios:
                with self.subTest(scenario=scenario):
                    proc = subprocess.run([str(exe), scenario], cwd=base,
                                          capture_output=True, text=True, timeout=5)
                    self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
