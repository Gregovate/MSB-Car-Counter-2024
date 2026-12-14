"""Check the shared capture layout through the build hook and the ELF tool."""
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

if __package__:
    from .test_beam_capture_runtime import HOST_STUBS
else:
    from test_beam_capture_runtime import HOST_STUBS

ROOT = Path(__file__).resolve().parents[1]
CHECK = ROOT / 'tools/check_capture_iram.py'
VERIFY = runpy.run_path(str(CHECK))['verify_elf']


def symbol_table():
    # A current Gate ELF has exactly the same ISR globals as Car, with no tail.
    lines = ['40080400 l F .iram0.text 30 _ZN12_GLOBAL__N_111captureEdgeEPv',
             '40080500 l F .iram0.text 30 _ZN12_GLOBAL__N_110appendEdgeEjj',
             '40080600 l F .iram0.text 30 _ZN12_GLOBAL__N_112readBeamPinsEv',
             '40080700 g F .iram0.text 10 gpio_intr_service',
             '40010800 g F *ABS* 10 esp_timer_get_time',
             '400d2000 g F .flash.text 30 flashFunction']
    for label in ('edges', 'head', 'dropped', 'maskA', 'maskB', 'highA', 'highB',
                  'captureMux', 'ringFilled', 'oldestWait', 'lastPins'):
        lines.append(f'3ffb1000 l O .dram0.data 04 _ZN12_GLOBAL__N_1{len(label)}{label}E')
    return '\n'.join(lines)


class CapturePlacement(unittest.TestCase):
    def test_platformio_after_link_without_display_task(self):
        # The old check selected a nonexistent global by looking for LivePassage.cpp.
        env = Mock()
        env.subst.side_effect = lambda key: {'$CC': 'gcc', '$PROJECT_DIR': 'gate'}[key]
        env.WhereIs.return_value = 'xtensa-esp32-elf-gcc.exe'
        runpy.run_path(str(CHECK), init_globals={'Import': lambda name: None, 'env': env})
        target, action = env.AddPostAction.call_args.args
        env.Depends.assert_called_once_with(target, '$PROJECT_DIR/tools/check_capture_iram.py')
        with patch('subprocess.check_output', side_effect=[symbol_table(), '', '', '']) as dump:
            action(source=[], target=['gate.elf'], env=env)
        self.assertEqual(dump.call_args_list[0].args[0],
                         ['xtensa-esp32-elf-objdump.exe', '-t', 'gate.elf'])

    def test_missing_and_flash_backed_state_fail_for_distinct_reasons(self):
        for label in ('edges', 'head', 'maskA', 'maskB', 'highA', 'highB', 'captureMux',
                      'dropped', 'ringFilled', 'oldestWait', 'lastPins'):
            with self.subTest(label=label):
                table = symbol_table()
                row = next(line for line in table.splitlines() if line.endswith(label+'E'))
                for replacement, message in [
                    ('', f'symbol for {label}, found 0'),
                    (row.replace('.dram0.data', '.flash.rodata'), 'Cache-unsafe ISR state: '+label),
                ]:
                    with patch('subprocess.check_output', return_value=table.replace(row, replacement)):
                        with self.assertRaisesRegex(RuntimeError, message):
                            VERIFY(Path('counter.elf'), 'objdump')

    def test_flash_call_inside_pin_reader_is_rejected(self):
        with patch('subprocess.check_output', side_effect=[
                symbol_table(), '', '', '40080600: 123456 call8 400d2000 <flashFunction>']):
            with self.assertRaisesRegex(RuntimeError, 'ISR calls flash-backed function: flashFunction'):
                VERIFY(Path('counter.elf'), 'objdump')

    @unittest.skipUnless(sys.platform.startswith('linux') and shutil.which('objdump')
                         and shutil.which('g++'), 'requires a native ELF toolchain')
    def test_actual_capture_symbols_and_cli(self):
        # Compile the production translation unit. Give the host GPIO stubs
        # ELF sections and preserve symbols whose simulated callers do no work.
        # This exercises the C++ names and section parser, not ESP32 placement.
        header = HOST_STUBS.replace('#define IRAM_ATTR',
            '#define IRAM_ATTR __attribute__((used, section(".iram0.text")))')
        header = header.replace('#define DRAM_ATTR',
            '#define DRAM_ATTR __attribute__((used, section(".dram0.data")))')
        header = header.replace('int64_t esp_timer_get_time()',
                                'extern "C" IRAM_ATTR int64_t esp_timer_get_time()')
        header += '\nextern "C" IRAM_ATTR void gpio_intr_service(){}\n'
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for folder in ('traffic', 'driver', 'soc'):
                (root / folder).mkdir()
            for stub in ('driver/gpio.h', 'soc/gpio_struct.h', 'esp_intr_alloc.h', 'esp_timer.h'):
                (root / stub).touch()
            (root / 'traffic/Firmware.h').write_text(header, encoding='utf-8')
            elf = root / 'counter.elf'
            subprocess.run(['g++', '-std=c++17', '-Os', '-I'+str(root), '-I'+str(ROOT/'include'),
                            str(ROOT/'src/services/BeamCapture.cpp'), '-x', 'c++', '-', '-o', str(elf)],
                           input='int main(){}', text=True, check=True)
            result = subprocess.run([sys.executable, str(CHECK), str(elf), '--objdump', 'objdump'],
                                    text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn('PASS: beam ISR', result.stdout)
