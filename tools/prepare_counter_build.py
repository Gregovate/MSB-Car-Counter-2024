"""Locate each counter's private build inputs before Windows library discovery."""
from pathlib import Path
import os
import re
import subprocess


PRIVATE_ROOT = Path("G:/Shared drives/Display Folders/Arduino Code/MSB-Counter-Private")


def shared_include(project, private_root):
    # Keep working laptop checkouts usable with Drive offline. A fresh checkout
    # reads only the header for the device identified by its checked-in source.
    if (project / "include/secrets.h").is_file():
        return None
    config = (project / "include/traffic/DeviceConfig.h").read_text(encoding="utf-8")
    device = re.search(r'^#define\s+THIS_MQTT_CLIENT\s+"esp(CarCounter|GateCounter)"', config, re.M)
    if not device:
        raise ValueError("Cannot identify CarCounter or GateCounter in DeviceConfig.h.")
    directory = private_root / device[1]
    if (directory / "secrets.h").is_file():
        return directory
    # PlatformIO may already have an operator-configured external include path.
    print(f"Private header lookup: expected {directory / 'secrets.h'} "
          f"or {project / 'include/secrets.h'}.")
    return None


def prepare(project, private_root=PRIVATE_ROOT):
    # The installer verifies the entire licensed library before publishing its
    # local copy. Reuse an installed library without contacting the shared drive.
    libraries = [p for p in (project / "lib").glob("ElegantOTAPro*")
                 if p.is_dir() and not p.name.startswith("ElegantOTAPro-staging-")]
    if len(libraries) == 1 and any((libraries[0] / sub / "ElegantOTAPro.h").is_file()
                                  for sub in ("src", "")):
        return
    command = ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
               "-File", str(project / "tools/Install-MSB-ElegantOTAPro.ps1"),
               "-ProjectPath", str(project)]
    package = private_root / "lib/ElegantOTAPro-3-1-4"
    if not os.getenv("MSB_ELEGANTOTA_SOURCE") and package.is_dir():
        command += ["-SourcePath", str(package)]
    subprocess.run(command, check=True)


if "Import" in globals():
    Import("env")
    if os.name == "nt" and not env.IsCleanTarget():
        project = Path(env.subst("$PROJECT_DIR"))
        directory = shared_include(project, PRIVATE_ROOT)
        if directory is not None:
            env.AppendUnique(CPPPATH=[str(directory)])
        prepare(project)
