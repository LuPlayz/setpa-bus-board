"""Build the on-screen preview of the board.

    python3 preview/build_preview.py [OUTPUT_FOLDER] [RECORDING.json]

Writes two files (into this folder unless another is given):
  bus-board-preview.html   open in any browser: shows live SEPTA buses on a drawing of the board
  bus-board-preview.artifact.html   the same page body, for publishing as a Claude artifact

Both carry a snapshot of the buses at build time, used when the page cannot
reach SEPTA (for example inside Claude, which blocks outside requests). An
optional recording (a list of {"at": ms, "buses": {route: [[id, dir, lon, lat,
heading], ...]}} frames) is played on a loop instead of the still snapshot.
Needs network access to www3.septa.org for the snapshot; without it the
snapshot is left out.
"""
import json, os, sys, time, urllib.error, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
out_dir = sys.argv[1] if len(sys.argv) > 1 else HERE
src = open(os.path.join(HERE, "..", "firmware", "src", "default_config.h")).read()
config = json.loads(src[src.index('R"json(') + 7:src.rindex(')json"')])

def get(url):
    with urllib.request.urlopen(url, timeout=25) as r: return json.load(r)
def clean(s): return " ".join((s or "").split())

snapshot = None
try:
    buses, detours = {}, {}
    for route in [r["id"] for r in config["routes"]]:
        data = get(f"https://www3.septa.org/api/TransitView/index.php?route={route}")
        buses[route] = [{"id": b.get("VehicleID") or b.get("label"), "dir": b.get("Direction", ""), "lon": float(b["lng"]), "lat": float(b["lat"]), "heading": b.get("heading")}
                        for b in (data.get("bus", []) if isinstance(data, dict) else []) if float(b["lat"] or 0) and float(b["lng"] or 0)]
        try: notices = get(f"https://www3.septa.org/api/BusDetours/index.php?route={route}")
        except urllib.error.HTTPError: notices = []          # SEPTA's detour feed rejects some routes (63)
        detours[route] = [[clean(d.get("start_location")), clean(d.get("end_location")), clean(d.get("current_message"))]
                          for e in notices for d in e.get("route_info", [])]
    snapshot = {"at": int(time.time() * 1000), "buses": buses, "detours": detours}
except Exception as e:
    print("no snapshot:", e, file=sys.stderr)

def js(value): return json.dumps(value, separators=(",", ":")).replace("<", "\\u003c")
page = open(os.path.join(HERE, "template.html")).read()
layout = json.load(open(os.path.join(HERE, "..", "board", "lamps.json")))
street = [{"c": l["col"], "r": l["row"]} for l in layout["lamps"] if l["role"] == "street"]
page = page.replace("/*CONFIG*/null", js(config)).replace("/*SNAPSHOT*/null", js(snapshot))
key = [{"route": l["route"], "x": l["x_in"], "y": l["y_in"]} for l in layout["lamps"] if l["role"] == "detour"]
replay = json.load(open(sys.argv[2])) if len(sys.argv) > 2 else None
page = page.replace("/*STREET*/null", js(street)).replace("/*KEY*/null", js(key)).replace("/*REPLAY*/null", js(replay))
os.makedirs(out_dir, exist_ok=True)
with open(os.path.join(out_dir, "bus-board-preview.artifact.html"), "w") as f: f.write(page)
with open(os.path.join(out_dir, "bus-board-preview.html"), "w") as f:
    f.write('<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
            '<style>body{margin:0}</style></head><body>' + page + "</body></html>")
print("wrote previews to", out_dir, "- snapshot:", "yes" if snapshot else "no")
