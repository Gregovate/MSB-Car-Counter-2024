"""Exercise the operator's uploader with a simulated counter on loopback."""
import hashlib
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import flash_counter_wifi as ota
import prepare_counter_build as prep


class WorkstationOTA(unittest.TestCase):
    def setUp(self):
        self.device, self.version = ota.identity(ROOT)
        self.assertIn(self.device, ota.PARK_ADDRESSES)
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.image = Path(self.tmp.name) / "fresh firmware.bin"
        role = "Car" if self.device == "espCarCounter" else "Gate"
        self.image.write_bytes(b'\xe9' + b'x' * 40 + self.version.encode() + b'\0' + f"Starting {role} Counter...\0".encode())
        self.current = dict(device=self.device, firmware=self.version, boot="old")
        self.new_boot = "new"
        self.reply_dropped = False
        self.writes = []
        case = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def reply(self, payload):
                self.send_response(200)
                self.end_headers()
                self.wfile.write(payload)

            def do_GET(self):
                if self.path == "/storageStatus":
                    self.reply(json.dumps(case.current).encode())
                else:
                    case.writes.append(self.path)
                    self.reply(b"OK")

            def do_POST(self):
                case.writes.append(self.path)
                case.upload = self.rfile.read(int(self.headers["Content-Length"]))
                case.content_type = self.headers["Content-Type"]
                case.current["boot"] = case.new_boot
                if not case.reply_dropped:
                    self.reply(b"OK")

        server = HTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval":0.01}, daemon=True)
        thread.start()
        self.addCleanup(server.server_close)
        self.addCleanup(thread.join, 1)
        self.addCleanup(server.shutdown)
        self.address = f"127.0.0.1:{server.server_port}"

    def call(self):
        ota.flash(ROOT, self.image, address=self.address, verify_seconds=.1, poll_seconds=.01)

    def test_upload_and_confirm_reboot_after_lost_reply(self):
        self.reply_dropped = True
        self.call()
        image = self.image.read_bytes()
        self.assertEqual(self.writes, ["/ota/start?mode=fr&hash=" + hashlib.md5(image).hexdigest(), "/ota/upload"])
        boundary = self.content_type.split("boundary=")[1].encode()
        self.assertIn(b'name="file"; filename="firmware.bin"', self.upload)
        self.assertTrue(self.upload.endswith(b"\r\n\r\n" + image + b"\r\n--" + boundary + b"--\r\n"))

    def test_address_labels_match_real_uploader_and_browser_scope(self):
        # Make an address edit fail visibly if it only updates one interface.
        targets = {"espGateCounter": ("Gate", "192.168.3.30"), "espCarCounter": ("Car", "192.168.3.31")}
        role, ip = targets[self.device]
        self.assertEqual(ota.flash_title(ROOT), f"{role} {ip} - Flash over Wi-Fi")
        self.assertEqual(ota.PARK_ADDRESSES, {k: v[1] for k, v in targets.items()})
        folder = ROOT / "tools/MSB-Counter-IP"
        manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["manifest_version"], 3)
        self.assertNotIn("permissions", manifest)
        self.assertNotIn("host_permissions", manifest)
        script, = manifest["content_scripts"]
        expected = {f"http://{address}/{path}" for _, address in targets.values()
                    for path in ("", "update*")}
        self.assertEqual(set(script["matches"]), expected)
        js = (folder / script["js"][0]).read_text(encoding="utf-8")
        for station, address in targets.values():
            self.assertIn(f"'{address}': '{station}'", js)

    def test_other_counter_image_with_same_version_stops_before_ota(self):
        self.image.write_bytes(self.image.read_bytes().replace(b"Starting ", b"Foreign "))
        with self.assertRaisesRegex(ValueError, "image does not identify"):
            self.call()
        self.assertEqual(self.writes, [])

    def test_wrong_device_stops_before_ota(self):
        self.current["device"] = "other"
        with self.assertRaisesRegex(RuntimeError, "identity"):
            self.call()
        self.assertEqual(self.writes, [])

    def test_same_firmware_without_reboot_is_unconfirmed(self):
        self.new_boot = "old"
        with self.assertRaisesRegex(RuntimeError, "not confirmed"):
            self.call()
        self.assertEqual(len(self.writes), 2)

    def test_existing_local_library_builds_offline(self):
        p = Path(self.tmp.name)
        header = p / "lib/ElegantOTAPro-3-1-4/src/ElegantOTAPro.h"
        header.parent.mkdir(parents=True)
        header.touch()
        with patch("prepare_counter_build.subprocess.run") as installer:
            prep.prepare(p)
            installer.assert_not_called()
