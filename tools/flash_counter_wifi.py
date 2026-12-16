"""Operator-invoked PlatformIO firmware OTA for the two park counters."""
import hashlib
import http.client
import json
from pathlib import Path
import re
import time
import uuid

PARK_ADDRESSES = {"espCarCounter": "192.168.3.31", "espGateCounter": "192.168.3.30"}


def identity(project):
    config = (project / "include/traffic/DeviceConfig.h").read_text(encoding="utf-8")
    main = (project / "src/main.cpp").read_text(encoding="utf-8")
    device = re.search(r'^#define\s+THIS_MQTT_CLIENT\s+"([^"]+)"', config, re.M)
    version = re.search(r'^const char FWVersion\[\]\s*=\s*"([^"]+)";', main, re.M)
    if not device or device[1] not in PARK_ADDRESSES or not version:
        raise ValueError("Cannot identify the production counter and firmware version in this checkout.")
    return device[1], version[1]


def flash_title(project):
    # Derive the button label from the same destination used by flash().
    device, _ = identity(project)
    role = "Gate" if device == "espGateCounter" else "Car"
    return f"{role} {PARK_ADDRESSES[device]} - Flash over Wi-Fi"


def request(address, method, path, body=None, headers=None, timeout=5):
    # A direct connection avoids proxy settings on the workstation. No redirects
    # or retries on OTA writes; loss of the POST reply can mean the ESP rebooted.
    conn = http.client.HTTPConnection(address, timeout=timeout)
    try:
        conn.request(method, path, body, headers or {})
        response = conn.getresponse()
        data = response.read(16384)
        if response.status != 200:
            raise RuntimeError(f"{address} {path.split('?')[0]} returned HTTP {response.status}.")
        return data
    finally:
        conn.close()


def status(address):
    return json.loads(request(address, "GET", "/storageStatus"))


def flash(project, image, *, address=None, verify_seconds=90, poll_seconds=2):
    device, version = identity(project)
    address = address or PARK_ADDRESSES[device]
    data = image.read_bytes()
    if len(data) < 32 or data[0] != 0xE9 or version.encode() + b"\0" not in data:
        raise ValueError(f"{image} is not an ESP32 firmware image for the checked-out version {version}.")
    # Both production binaries have the same name and can share a version.
    # Their existing serial startup banners identify the linked image uniquely.
    role = "Car" if device == "espCarCounter" else "Gate"
    if f"Starting {role} Counter...\0".encode() not in data:
        raise ValueError(f"The firmware image does not identify itself as {device}.")
    before = status(address)
    if before.get("device") != device or not before.get("boot"):
        raise RuntimeError(f"Expected {device} at {address}. Device identity or boot time could not be verified.")
    print(f"Flashing {device} at {address}: {before.get('firmware')} -> {version}", flush=True)

    # ElegantOTA file mode verifies the digest against the inactive firmware slot.
    digest = hashlib.md5(data).hexdigest()
    boundary = "MSBCounter" + uuid.uuid4().hex
    header = (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="firmware.bin"\r\n'
              'Content-Type: application/octet-stream\r\n\r\n').encode()
    body = header + data + f"\r\n--{boundary}--\r\n".encode()
    request(address, "GET", f"/ota/start?mode=fr&hash={digest}")
    try:
        request(address, "POST", "/ota/upload", body,
                {"Content-Type": f"multipart/form-data; boundary={boundary}"}, timeout=90)
    except (OSError, http.client.HTTPException) as exc:
        print(f"Upload reply interrupted ({exc}). Checking the counter after reboot.", flush=True)

    deadline = time.monotonic() + verify_seconds
    while time.monotonic() < deadline:
        try:
            after = status(address)
        except (OSError, http.client.HTTPException, RuntimeError, ValueError):
            after = {}
        if (after.get("device") == device and after.get("firmware") == version
                and after.get("boot") and after["boot"] != before["boot"]):
            print(f"VERIFIED  {device}  {version}  boot {after['boot']}  {address}", flush=True)
            return
        time.sleep(poll_seconds)
    raise RuntimeError(f"Upload sent once. {device} has not confirmed a new boot running {version}. Check its File Manager.")


if "Import" in globals():
    Import("env")

    def upload_counter(source, target, env):
        flash(Path(env.subst("$PROJECT_DIR")), Path(source[0].get_abspath()))

    # The normal ESP32 binary builder checks program size and runs the ELF link checks.
    env.AddCustomTarget("flash_wifi", "$BUILD_DIR/${PROGNAME}.bin", upload_counter,
                        title=flash_title(Path(env.subst("$PROJECT_DIR"))),
                        description="Build, flash and verify this park counter")
