"""Exercise the three PCs' shared layout using fixture files and renamed checkouts."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import prepare_counter_build as build


class PrivateBuildInputs(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.project = Path(temporary.name) / "renamed checkout"
        config = self.project / "include/traffic/DeviceConfig.h"
        config.parent.mkdir(parents=True)
        # Use the real device identity from whichever repository is under test.
        config.write_bytes((ROOT / "include/traffic/DeviceConfig.h").read_bytes())
        self.shared = Path(temporary.name) / "Shared drives/Display Folders/Arduino Code/MSB-Counter-Private"
        self.role = "GateCounter" if '"espGateCounter"' in config.read_text() else "CarCounter"
        for role in ("CarCounter", "GateCounter"):
            folder = self.shared / role
            folder.mkdir(parents=True)
            (folder / "secrets.h").write_text("// synthetic " + role)

    def test_correct_role_from_renamed_checkout(self):
        self.assertEqual(build.shared_include(self.project, self.shared), self.shared / self.role)
        self.assertFalse((self.project / "include/secrets.h").exists())

    def test_sibling_header_never_used_for_missing_role(self):
        (self.shared / self.role / "secrets.h").unlink()
        with patch("builtins.print") as log:
            self.assertIsNone(build.shared_include(self.project, self.shared))
        self.assertIn(str(self.shared / self.role / "secrets.h"), log.call_args.args[0])

    def test_laptop_header_usable_offline(self):
        local = self.project / "include/secrets.h"
        local.write_text("// local fixture")
        self.assertIsNone(build.shared_include(self.project, self.shared))
        self.assertIsNone(build.shared_include(self.project, self.shared / "offline"))
        self.assertEqual(local.read_text(), "// local fixture")

    def test_shared_package_sent_to_existing_installer(self):
        package = self.shared / "lib/ElegantOTAPro-3-1-4"
        package.mkdir(parents=True)
        with patch.dict(build.os.environ, {"MSB_ELEGANTOTA_SOURCE": ""}), \
             patch.object(build.subprocess, "run") as installer:
            build.prepare(self.project, self.shared)
        command = installer.call_args.args[0]
        self.assertEqual(command[-4:], ["-ProjectPath", str(self.project), "-SourcePath", str(package)])
        with patch.dict(build.os.environ, {"MSB_ELEGANTOTA_SOURCE": "explicit"}), \
             patch.object(build.subprocess, "run") as installer:
            build.prepare(self.project, self.shared)
        self.assertNotIn("-SourcePath", installer.call_args.args[0])
