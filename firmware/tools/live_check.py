"""Fetch live data from SEPTA and show what the board would display right now.

    python3 firmware/tools/live_check.py

Needs g++ and network access to www3.septa.org.
"""
import json, os, subprocess, tempfile, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__))
tmp = tempfile.gettempdir()
exe = os.path.join(tmp, "busboard_live_check")
subprocess.run(["g++", "-std=c++17", "-I", os.path.join(HERE, "..", "src", "core"), os.path.join(HERE, "live_check.cpp"), "-o", exe], check=True)

src = open(os.path.join(HERE, "..", "src", "default_config.h")).read()
config = json.loads(src[src.index('R"json(') + 7:src.rindex(')json"')])
legs = os.path.join(tmp, "busboard_legs.tsv")
with open(legs, "w") as f:
    for row in config["countdown"]:
        f.write(f"ROW\t{row['route']} {row['legs'][0]['dir']}\t{row['stop']}\n")
        for leg in row["legs"]:
            f.write(f"LEG\t{leg['dir']}\n")
            for lon, lat, minutes in leg["pts"]: f.write(f"PT\t{lon}\t{lat}\t{minutes}\n")

def get(url):
    with urllib.request.urlopen(url, timeout=25) as r: return json.load(r)
def clean(s): return " ".join((s or "").split())

lines = []
for route in [r["id"] for r in config["routes"]]:
    for b in get(f"https://www3.septa.org/api/TransitView/index.php?route={route}").get("bus", []):
        lines.append("\t".join(["BUS", route, b.get("Direction", ""), str(b["lng"]), str(b["lat"]), clean(b.get("next_stop_name"))]))
    for entry in get(f"https://www3.septa.org/api/BusDetours/index.php?route={route}"):
        for d in entry.get("route_info", []):
            lines.append("\t".join(["DET", route, clean(d.get("start_location")), clean(d.get("end_location")), clean(d.get("current_message"))]))
print(subprocess.run([exe, legs], input="\n".join(lines) + "\n", text=True, capture_output=True).stdout, end="")
