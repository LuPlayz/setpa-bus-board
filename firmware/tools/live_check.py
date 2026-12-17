"""Fetch live data from SEPTA and show what the board would display right now.

    python3 firmware/tools/live_check.py

Needs g++ and network access to www3.septa.org.
"""
import json, os, subprocess, tempfile, urllib.error, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__))
tmp = tempfile.gettempdir()
exe = os.path.join(tmp, "busboard_live_check")
subprocess.run(["g++", "-std=c++17", "-I", os.path.join(HERE, "..", "src", "core"), os.path.join(HERE, "live_check.cpp"), "-o", exe], check=True)

src = open(os.path.join(HERE, "..", "src", "default_config.h")).read()
config = json.loads(src[src.index('R"json(') + 7:src.rindex(')json"')])
def get(url):
    with urllib.request.urlopen(url, timeout=25) as r: return json.load(r)
def clean(s): return " ".join((s or "").split())

lines = []
for route in [r["id"] for r in config["routes"]]:
    data = get(f"https://www3.septa.org/api/TransitView/index.php?route={route}")
    for b in (data.get("bus", []) if isinstance(data, dict) else []):      # SEPTA sends [] when a route has no buses out
        lines.append("\t".join(["BUS", route, b.get("Direction", ""), str(b["lng"]), str(b["lat"]), clean(b.get("next_stop_name")), str(b.get("heading") or "")]))
    try: notices = get(f"https://www3.septa.org/api/BusDetours/index.php?route={route}")
    except urllib.error.HTTPError as e:
        notices = []; print(f"(SEPTA's detour feed does not know route {route}: HTTP {e.code}; its detour lamp stays off)")
    for entry in notices:
        for d in entry.get("route_info", []):
            lines.append("\t".join(["DET", route, clean(d.get("start_location")), clean(d.get("end_location")), clean(d.get("current_message"))]))
print(subprocess.run([exe], input="\n".join(lines) + "\n", text=True, capture_output=True).stdout, end="")
