"""Fetch live bus positions from SEPTA and show which lamp each would light.

    python3 firmware/tools/live_check.py

Needs g++ and network access to www3.septa.org.
"""
import json, os, subprocess, tempfile, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__))
exe = os.path.join(tempfile.gettempdir(), "busboard_live_check")
subprocess.run(["g++", "-std=c++17", "-I", os.path.join(HERE, "..", "src", "core"), os.path.join(HERE, "live_check.cpp"), "-o", exe], check=True)
lines = []
for route in ["4", "7", "29", "45", "47", "57", "64", "79"]:
    with urllib.request.urlopen(f"https://www3.septa.org/api/TransitView/index.php?route={route}", timeout=25) as r:
        for b in json.load(r).get("bus", []):
            lines.append("\t".join([route, b.get("Direction", ""), str(b["lng"]), str(b["lat"]), b.get("next_stop_name") or ""]))
print(subprocess.run([exe], input="\n".join(lines) + "\n", text=True, capture_output=True).stdout, end="")
