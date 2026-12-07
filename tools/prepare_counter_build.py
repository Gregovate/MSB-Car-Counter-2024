"""Provision the ignored, licensed dependency on a Windows build PC before library discovery."""
import os
from pathlib import Path
import subprocess


def prepare(project):
    # A working local copy supports builds when Drive for desktop is offline.
    libraries = [p for p in (project / "lib").glob("ElegantOTAPro*")
                 if p.is_dir() and not p.name.startswith("ElegantOTAPro-staging-")]
    if len(libraries) == 1 and any((libraries[0] / sub / "ElegantOTAPro.h").is_file()
                                  for sub in ("src", "")):
        return
    subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                    "-File", str(project / "tools/Install-MSB-ElegantOTAPro.ps1"),
                    "-ProjectPath", str(project)], check=True)


if "Import" in globals():
    Import("env")
    if os.name == "nt" and not env.IsCleanTarget():
        prepare(Path(env.subst("$PROJECT_DIR")))
