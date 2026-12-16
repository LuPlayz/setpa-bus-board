"""Publish the current software so boards update themselves over Wi-Fi.

    python3 firmware/tools/release.py

Raise FW_VERSION in firmware/src/version.h first. This builds the firmware and copies it to
firmware/release/ with its version number. Commit and push that folder: every board checks it
a minute after starting and then every six hours, and installs a build with a higher number.
"""
import os, re, shutil, subprocess
HERE = os.path.dirname(os.path.abspath(__file__)); FW = os.path.dirname(HERE)
version = int(re.search(r"#define FW_VERSION (\d+)", open(os.path.join(FW, "src", "version.h")).read()).group(1))
subprocess.run(["pio", "run"], cwd=FW, check=True)
out = os.path.join(FW, "release"); os.makedirs(out, exist_ok=True)
shutil.copyfile(os.path.join(FW, ".pio", "build", "esp32dev", "firmware.bin"), os.path.join(out, "firmware.bin"))
open(os.path.join(out, "version.txt"), "w").write(f"{version}\n")
print("published version", version, "-", os.path.getsize(os.path.join(out, "firmware.bin")), "bytes")
