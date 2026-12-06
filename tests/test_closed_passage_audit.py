from pathlib import Path
import subprocess
import tempfile
import unittest


class ClosedPassageAudit(unittest.TestCase):
    def test_complete_and_damaged_records_for_both_counters(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / 'audit'
            freertos = Path(td) / 'freertos'
            freertos.mkdir()
            (freertos / 'FreeRTOS.h').write_text("""
#pragma once
constexpr int pdPASS=1, tskIDLE_PRIORITY=0;
bool allowAuditTask=false;
void (*entry)(void*)=nullptr;
void* context=nullptr;
int xTaskCreate(void (*task)(void*), const char*, int, void* arg, int, void*) {
    entry=task;context=arg;return allowAuditTask?pdPASS:0;
}
void runAuditTask(){entry(context);}
void vTaskDelete(void*){}
""")
            (freertos / 'task.h').write_text('#pragma once\n')
            subprocess.run(['g++', '-DCHECK_AUDIT_WORKER', '-I'+td, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I'+str(root/'include'), str(root/'tests/closed_passage_audit_test.cpp'),
                            '-o', str(exe)], check=True)
            for role in ('GC', 'CC'):
                subprocess.run([str(exe), role], check=True)
