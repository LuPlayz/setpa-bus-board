"""Build the board's default settings (firmware/src/default_config.h) from SEPTA's schedule data.

For each countdown row it finds the stops a bus passes on its way to the home
stop and SEPTA's scheduled minutes from each one, so the board can turn a bus's
position into "minutes away" even when the bus is still far outside the map.

    python3 firmware/tools/gen_config.py PATH_TO_GTFS_BUS_FOLDER

The folder is google_bus.zip unpacked, from
https://github.com/septadev/GTFS/releases/latest/download/gtfs_public.zip
To change the home stops or routes, edit ROUTES and ROWS below and run again.
The printed "countdown" block can also be pasted into the board's settings page.
"""
import collections, csv, json, os, statistics, sys

ROUTES = [("4", "ff9a2e"), ("7", "f4f1ea"), ("29", "ff5a3c"), ("45", "45d6d6"),
          ("47", "ffd23c"), ("57", "4da3ff"), ("64", "e06bd8"), ("79", "5fd06a")]
# route, GTFS direction_id, compass direction of travel at the stop, stop name
ROWS = [("29", "0", "E", "Morris St & 5th St"),
        ("29", "1", "W", "Tasker St & 5th St"),
        ("57", "1", "N", "Moyamensing Av & Morris St"),
        ("57", "0", "S", "Moyamensing Av & Morris St"),
        ("47", "1", "N", "7th St & Morris St"),
        ("47", "0", "S", "8th St & Morris St")]
ZONES = [{"route": "64", "dir": "", "c0": -1, "c1": 13.4, "r0": -1, "r1": 1.5, "to_row": 0},
         {"route": "57", "dir": "S", "c0": 9.5, "c1": 11.8, "r0": -1, "r1": 1.3, "to_row": 0},
         {"route": "57", "dir": "", "c0": 10.2, "c1": 11.2, "r0": 5.5, "r1": 9.5, "to_col": 10.5}]
MAX_MINUTES = 45

def read(folder, name):
    with open(os.path.join(folder, name), newline="", encoding="utf-8-sig") as f:
        yield from csv.DictReader(f)

def seconds(t):
    h, m, s = t.split(":"); return int(h) * 3600 + int(m) * 60 + int(s)

def main(folder):
    stops = {s["stop_id"]: (" ".join(s["stop_name"].split()), s["stop_lat"], s["stop_lon"]) for s in read(folder, "stops.txt")}
    want = {r for r, _, _, _ in ROWS}
    trips = {t["trip_id"]: (t["route_id"], t["direction_id"]) for t in read(folder, "trips.txt") if t["route_id"] in want}
    times = collections.defaultdict(list)
    for st in read(folder, "stop_times.txt"):
        if st["trip_id"] in trips and st["arrival_time"]:
            times[st["trip_id"]].append((int(st["stop_sequence"]), st["stop_id"], seconds(st["arrival_time"]), seconds(st["departure_time"] or st["arrival_time"])))
    def usual(route, direction, name):
        """Most common stop pattern for a route and direction, up to and including the named stop
        (or the last stop if name is None), with the median minutes from each stop to that end."""
        patterns = collections.defaultdict(list)
        for trip, (r, d) in trips.items():
            if (r, d) != (route, direction): continue
            seq = sorted(times[trip])
            at = len(seq) - 1 if name is None else next((i for i, x in enumerate(seq) if stops[x[1]][0] == name), None)
            if at is None or at < 1: continue
            arrive = seq[at][2]
            patterns[tuple(x[1] for x in seq[:at + 1])].append([(arrive - x[3]) / 60 for x in seq[:at + 1]])
        if not patterns: return [], 0, 0
        pattern, runs = max(patterns.items(), key=lambda kv: len(kv[1]))
        pts = [[round(float(stops[sid][2]), 5), round(float(stops[sid][1]), 5), max(0.0, statistics.median(run[i] for run in runs))]
               for i, sid in enumerate(pattern)]
        pts[-1][2] = 0.0
        return pts, len(runs), sum(map(len, patterns.values()))

    opposite = {"N": "S", "S": "N", "E": "W", "W": "E"}
    countdown = []
    for route, direction, compass, name in ROWS:
        pts, n, total = usual(route, direction, name)
        if not pts: sys.exit(f"No trips on route {route} direction {direction} stop at {name!r}")
        pts = [p for p in pts if p[2] <= MAX_MINUTES]
        legs = [{"dir": compass, "pts": [[p[0], p[1], round(p[2], 1)] for p in pts]}]
        note = ""
        if pts[0][2] < 30:       # the route starts close by: also watch buses still heading out to turn round
            base = pts[0][2]
            back, _, _ = usual(route, "1" if direction == "0" else "0", None)
            back = [[p[0], p[1], round(p[2] + base, 1)] for p in back if p[2] + base <= MAX_MINUTES]
            if len(back) > 1:
                legs.append({"dir": opposite[compass], "pts": back})
                note = f"; plus {len(back)} stops of the outbound run, as a minimum time"
        countdown.append({"route": route, "stop": name, "legs": legs})
        print(f"route {route} {compass} to {name}: {n} of {total} trips share the usual path; {len(pts)} stops, "
              f"from {pts[0][2]:.1f} min away{note}", file=sys.stderr)

    def block(key, items):
        return f'  "{key}": [\n' + ",\n".join("    " + json.dumps(i, separators=(", ", ": ")) for i in items) + "\n  ]"
    layout = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "board", "lamps.json")))
    hidden = json.dumps(layout.get("hidden_before", []))
    body = ("{\n" + '  "brightness": 140,\n  "tail_level": 28,\n  "fetch_seconds": 24,\n  "hidden_before": ' + hidden + ',\n'
            + block("routes", [{"id": r, "color": c} for r, c in ROUTES]) + ",\n" + block("zones", ZONES) + ",\n"
            + block("countdown", countdown) + "\n}")
    json.loads(body)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "default_config.h")
    with open(out, "w") as f:
        f.write("// Generated by firmware/tools/gen_config.py from SEPTA's schedule data. Do not edit by hand.\n"
                "// Settings the board starts with. They can be changed later on the board's settings page\n"
                "// without re-flashing; that copy is kept in the board's storage.\n"
                "#pragma once\nstatic const char DEFAULT_CONFIG[] = R\"json(" + body + ")json\";\n")
    print(block("countdown", countdown))
    print(f"wrote {os.path.normpath(out)} ({len(body)} bytes of settings)", file=sys.stderr)

if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    main(sys.argv[1])
