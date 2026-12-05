"""Work out where each east-west street on the board sits, from SEPTA's stop positions.

The board's position fit turns longitude and latitude into (column, raw row). The streets are not
evenly spaced and some are not parallel (Washington, Carpenter and Christian close in on each other
towards the river), so each street gets its own line: raw row = a + b * column. gen_board_data.py
carries the result; run this again only if the map's streets change.

    python3 firmware/tools/fit_rows.py PATH_TO_GTFS_BUS_FOLDER
"""
import collections, csv, os, sys

FIT = [[601.5772301207958, -130.05856085499516, 50412.71398664176], [-120.13102108621885, -815.8229725579321, 23552.228805287905]]
NS = ["BROAD", "13TH", "12TH", "11TH", "10TH", "9TH", "8TH", "7TH", "6TH", "5TH", "4TH", "3RD", "2ND", "FRONT"]
EW = ["SOUTH", "BAINBRIDGE", "FITZWATER", "CATHARINE", "CHRISTIAN", "CARPENTER", "WASHINGTON", "ELLSWORTH", "FEDERAL", "WHARTON", "REED",
      "DICKINSON", "TASKER", "MORRIS", "MOORE", "MIFFLIN", "MCKEAN", "SNYDER", "JACKSON", "WOLF", "RITNER", "PORTER", "SHUNK", "OREGON"]

def main(folder):
    pts = collections.defaultdict(list)
    with open(os.path.join(folder, "stops.txt"), newline="", encoding="utf-8-sig") as f:
        for s in csv.DictReader(f):
            if not s["stop_lat"] or " & " not in s["stop_name"]: continue
            a, b = [p.split()[0].upper() for p in s["stop_name"].split(" & ")[:2] if p.split()] or ("", "")
            ew, ns = (a, b) if a in EW and b in NS else (b, a) if b in EW and a in NS else (None, None)
            if not ew: continue
            lon, lat = float(s["stop_lon"]), float(s["stop_lat"])
            c = FIT[0][0] * lon + FIT[0][1] * lat + FIT[0][2]; r = FIT[1][0] * lon + FIT[1][1] * lat + FIT[1][2]
            if abs(c - NS.index(ns)) < 0.6: pts[ew].append((c, r))
    for name in EW:
        p = pts[name]; n = len(p)
        mc = sum(c for c, _ in p) / n; mr = sum(r for _, r in p) / n
        var = sum((c - mc) ** 2 for c, _ in p)
        b = sum((c - mc) * (r - mr) for c, r in p) / var if var > 1 else 0.0
        a = mr - b * mc
        worst = max(abs(r - (a + b * c)) for c, r in p)
        print(f'    ("{name}", {a:.3f}, {b:.4f}),   # {n} stops, worst miss {worst:.2f} rows')

if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    main(sys.argv[1])
