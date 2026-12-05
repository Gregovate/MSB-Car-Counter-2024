"""Exercise the authorized production cutover on two copies of the native flash banks."""
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class CarDec4Boot(unittest.TestCase):
    def test_cutover_and_power_loss(self):
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / 'car-cutover'
            subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-I'+str(ROOT/'include'), str(ROOT/'tests/car_dec4_boot_test.cpp'),
                            '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_production_boot_guards_and_sd_preservation(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            for name in ('traffic/Firmware.h', 'traffic/Esp32JournalPartition.h', 'Preferences.h'):
                stub = root/name
                stub.parent.mkdir(parents=True, exist_ok=True)
                stub.write_text('#pragma once\n')
            exe = root/'boot'
            subprocess.run(['g++', '-x', 'c++', '-std=c++17', '-O2', '-Werror', '-Wall', '-Wextra',
                            '-I'+str(root), '-I'+str(ROOT/'include'), str(ROOT/'tests/car_dec4_setup_fixture.inc'),
                            '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
