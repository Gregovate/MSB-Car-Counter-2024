"""Run the production clean-night path and the persisted incident protocol."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class CleanNightPolicy(unittest.TestCase):
    def test_clean_night_and_incident(self):
        source = (ROOT/'src/services/TrafficJournal.cpp').read_text()
        policy = source[source.index('namespace {\ntraffic::CleanNightReceipt'):source.index('void initializeTrafficJournal()')]
        worker = source[source.index('bool verifyMixedPatrolBank('):source.index('void serviceTrafficJournal(')]
        harness = (ROOT/'tests/clean_night_fixture.inc').read_text()
        with tempfile.TemporaryDirectory() as td:
            path = Path(td)
            src = path/'policy.cpp'
            src.write_text(harness.replace('POLICY_SOURCE', policy).replace('WORKER_SOURCE',worker))
            exe = path/'policy'
            subprocess.run(['g++','-std=c++17','-O2','-Werror','-Wall','-Wextra','-I'+str(ROOT/'include'),
                            '-I'+str(ROOT/'tests'),str(src),'-o',str(exe)],check=True)
            for case in ('healthy','power','failure','offline','interrupt','foreign','broken','mixed','full','missed-close','bad-tail','card-swap','patrol','patrol-power','protected','six-am','audit-day','audit-overnight','audit-damaged','audit-swap','audit-race',
                         'close-day','close-night','close-next','close-damaged','close-race',
                         'close-swap','close-checkpoint','close-busy','close-open','close-start',
                         'close-nvs','close-patrol','probe-car','probe-gate','probe-race','probe-multi','probe-carried','probe-new'):
                subprocess.run([str(exe),case],check=True, timeout=12)
