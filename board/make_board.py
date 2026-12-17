"""Generate the print files for the South Philadelphia bus lamp board (24 x 36 in).

Lamps sit only at corners a bus route passes (LAYOUT = "routes"); the earlier
every-corner layout is kept in variants/every-corner/. Three looks share one
set of lamp positions, so the drilling is the same whichever is printed:
  classic     dark green panel, brass trim, title banner   (files in this folder)
  modelboard  matte black signal-tower board, engraved lettering, white plates
  enamel      grey-green enamel control panel, black lettering, black plates
  classic-no-streets  the classic look without street lines: lamps, names, routes
The two plainer looks are written to variants/<name>/.

For each look:
  bus-board-base-24x36.pdf   The sheet to print: streets, street names, lamp
                             holes and empty label slots. No routes, so it
                             never needs reprinting when SEPTA changes them.
  magnet-labels-letter.pdf   Route labels, stop labels, route-number discs and
                             arrows to print on magnetic sheet and cut out.
  bus-board-guide-24x36.pdf  Placement guide: the base with every route line
                             and label drawn where the tape and magnets go.
lamps.json holds the hole positions (inches from the sheet's top-left corner)
and each lamp's role, for the firmware.

To change a route, edit ROUTES / BULLETS / ARROWS / COUNT_ROWS below and run
    python3 make_board.py
Only the guides and the magnet sheets change; the base sheets stay the same.

The map is schematic: streets sit on an even 1.5 in grid. Route paths were
traced from SEPTA's published GTFS schedule data (feed v202611220, Nov 2026).
"""
import json, math, os
from reportlab.pdfgen import canvas
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.colors import HexColor

HERE = os.path.dirname(os.path.abspath(__file__))
for w in ("Medium", "SemiBold", "Bold"):
    pdfmetrics.registerFont(TTFont("BC-" + w, os.path.join(HERE, "fonts", f"BarlowCondensed-{w}.ttf")))
pdfmetrics.registerFont(TTFont("RG", os.path.join(HERE, "fonts", "routed-gothic.ttf")))
# Nimbus Sans is an open equivalent of Helvetica, the typeface of SEPTA's wordmark and older signs.
# Not used by the current looks; kept so a theme can switch to it ("NimbusSans-Bold", "NimbusSansNarrow-Bold" ...).
for w in ("NimbusSans-Bold", "NimbusSans-Regular", "NimbusSansNarrow-Bold", "NimbusSansNarrow-Regular"):
    pdfmetrics.registerFont(TTFont(w, os.path.join(HERE, "fonts", w + ".ttf")))
LOGO = os.path.join(HERE, "assets", "septa-logo.png")   # SEPTA's logo, supplied by the owner; a SEPTA trademark
SHOW_LOGO = not os.environ.get("NO_LOGO")   # NO_LOGO=1 leaves the logo off, for mockups shown elsewhere

W_IN, H_IN = 24.0, 30.0
# Vertical layout for each sheet height (inches): map top, header shift, key and countdown positions.
DIMS = {30: dict(h=30.0, y0=3.3, hdr=0.0, ky=21.25, key_pitch=0.9, cy=24.45, count_pitch=0.85),
        36: dict(h=36.0, y0=4.4, hdr=0.5, ky=22.9, key_pitch=1.1, cy=27.3, count_pitch=1.25)}
D = DIMS[30]
PITCH = 1.5                      # inches between street lamps
X0, Y0 = 2.75, 3.3               # Broad & Washington
HOLE = 12 / 25.4                 # 12 mm lamp hole
COLS = ["BROAD", "13TH", "12TH", "11TH", "10TH", "9TH", "8TH", "7TH", "6TH", "5TH", "4TH", "3RD", "2ND", "FRONT"]
ROWS = ["WASHINGTON", "ELLSWORTH", "FEDERAL", "WHARTON", "REED", "DICKINSON", "TASKER", "MORRIS", "MOORE", "MIFFLIN", "McKEAN", "SNYDER"]
# Extra streets drawn north of Washington and south of Snyder in the tall map. RN / RS = how many are in use.
NORTH = ["SOUTH ST", "BAINBRIDGE", "FITZWATER", "CATHARINE", "CHRISTIAN", "CARPENTER"]
SOUTH = ["JACKSON", "WOLF", "RITNER", "PORTER", "SHUNK", "OREGON"]
PITCH_Y = 1.5   # inches between rows; the tall map squeezes this to fit South St to Oregon Ave
RN = RS = 0
def row_name(j): return NORTH[len(NORTH) + j] if j < 0 else ROWS[j] if j < 12 else SOUTH[j - 12]
HOME = (9, 7)                    # 5th & Morris
KEY_W, COUNT_W, LABEL_H = 3.0, 7.5, 0.54   # label slot sizes, inches

THEMES = {
    "classic": dict(dir="", bg="#1d3530", line="#eadfc2", line_a=0.5, text="#eadfc2", accent="#c9a24a", hole="#0b1815",
                    ring="#eadfc2", ring_w=0.012, ring_a=0.55, plate="#efe5cc", plate_text="#2b2a26", plate_edge="#c9a24a",
                    slot="#162a26", slot_edge="#c9a24a", home="#c9a24a", casing=None, plain=False, logo=True,
                    f_bold="BC-Bold", f_semi="BC-SemiBold", f_med="BC-Medium", fscale=1.0),
    "modelboard": dict(dir="variants/modelboard", bg="#121413", line="#e9e7df", line_a=0.6, text="#e9e7df", accent="#e9e7df", hole="#000000",
                    ring="#8d8d88", ring_w=0.03, ring_a=1.0, plate="#e9e7df", plate_text="#121413", plate_edge=None,
                    slot="#090a09", slot_edge="#5c5c58", home="#e9e7df", casing=None, plain=True,
                    f_bold="RG", f_semi="RG", f_med="RG", fscale=0.86),
    "enamel": dict(dir="variants/enamel", bg="#a9b1a2", line="#1d1f1c", line_a=0.85, text="#1d1f1c", accent="#1d1f1c", hole="#0c0d0c",
                    ring="#3a3d38", ring_w=0.03, ring_a=1.0, plate="#1b1c1a", plate_text="#f1efe8", plate_edge=None,
                    slot="#98a091", slot_edge="#1d1f1c", home="#9c231c", casing="#1d1f1c", plain=True,
                    f_bold="RG", f_semi="RG", f_med="RG", fscale=0.86),
}
THEMES["classic-no-streets"] = dict(THEMES["classic"], dir="variants/classic-no-streets", streets=False)
T = THEMES["classic"]

# colour, sideways offset (in) so shared streets show both lines, name, paths in (col,row)
ROUTES = {
    "4":  ("#ff9a2e", 0.0,  "BROAD-PATTISON TO FERN ROCK",       [[(0, -0.3), (0, 11.5)]]),
    "7":  ("#f4f1ea", -0.07, "PIER 70 TO 33RD-DAUPHIN",           [[(13.5, 11), (13, 11), (13, 4), (13.5, 4)], [(13.5, 6), (13.5, 11)]]),
    "29": ("#ff5a3c", 0.0,  "PIER 70 TO 33RD-DICKINSON",         [[(-0.3, 7), (13, 7), (13, 6), (13.5, 6)], [(13.5, 6), (-0.3, 6)]]),
    "45": ("#45d6d6", 0.0,  "BROAD-OREGON TO 12TH-VINE",         [[(2, -0.3), (2, 11.5)], [(3, 11.5), (3, 6), (4, 4), (3, 4), (3, -0.3)]]),
    "47": ("#ffd23c", 0.0,  "WHITMAN PLAZA TO 5TH-GODFREY",      [[(6, -0.3), (6, 11.5)], [(7, 11.5), (7, -0.3)]]),
    "57": ("#4da3ff", -0.07, "WHITMAN PLAZA TO FERN ROCK",        [[(10, -0.3), (10, 0), (11.5, 0), (11, 3), (11, 5), (10.5, 6), (10.5, 9), (10, 10), (10, 11.5)],
                                                                  [(12, 11.5), (12, 11), (10, 11), (10, 10)], [(11, 5), (11, -0.3)]]),
    "64": ("#e06bd8", 0.07, "50TH-PARKSIDE TO PIER 70",          [[(-0.3, 0), (13, 0), (13, 4), (13.5, 4)]]),
    "79": ("#5fd06a", 0.07, "COLUMBUS COMMONS TO 40TH-MARKET",   [[(-0.3, 11), (13.5, 11)]]),
}
KEY_ORDER = ["4", "7", "29", "45", "47", "57", "64", "79"]
BULLETS = {"4": [(0, 1.5), (0, 9.5)], "7": [(13, 8.5)], "29": [(1.5, 7), (8.5, 7), (1.5, 6), (8.5, 6)],
           "45": [(2, 2.5), (3, 8.5)], "47": [(6, 2.5), (7, 9.5)], "57": [(10.5, 7.5), (11, 1.5), (10, 10.5)],
           "64": [(4.5, 0), (13, 2.5)], "79": [(4.5, 11), (8.5, 11)]}
# One-way streets get one arrow; two-way routes get a facing pair. (route, col, row, degrees: 0=east, 90=south)
ARROWS = [("29", 5.5, 7, 0), ("29", 5.5, 6, 180), ("45", 2, 5.5, 90), ("45", 3, 9.5, 270),
          ("47", 6, 5.5, 90), ("47", 7, 5.5, 270),
          ("4", 0, 4.5, 90), ("4", 0, 5.5, 270), ("64", 7.5, 0, 0), ("64", 8.5, 0, 180),
          ("79", 1.5, 11, 0), ("79", 2.5, 11, 180), ("57", 10.5, 6.5, 90), ("57", 10.5, 8.5, 270)]
MOYAMENSING = [(11.5, 0), (11, 3), (11, 5), (10.5, 6), (10.5, 9), (10, 10), (10, 11)]
PASSYUNK = [(6.5, 0), (0, 11)]
COUNT_ROWS = ["29 EAST  ·  MORRIS & 5TH", "29 WEST  ·  TASKER & 5TH", "57 NORTH  ·  MOYAMENSING & MORRIS",
              "57 SOUTH  ·  MOYAMENSING & MORRIS", "47 NORTH  ·  7TH & MORRIS", "47 SOUTH  ·  8TH & MORRIS"]
COUNT_STEPS = ["20+", "20", "15", "10", "6", "4", "2", "DUE"]

# Which corners get a lamp: "routes" = only corners a bus route passes; "corners" = every corner.
LAYOUT = "routes"
MAX_HOP = 3.0   # assumed usable wire length between neighbouring pixels on the LED string, inches

# The tall map, South St to Oregon Ave. Rows count from Washington = 0, so South St is -6 and Oregon is 17.
ROUTES_TALL = {
    "4":  ("#ff9a2e", 0.0,  "BROAD-PATTISON TO FERN ROCK",    [[(0, -6.3), (0, 17.3)]]),
    "7":  ("#f4f1ea", -0.14, "PIER 70 TO 33RD-DAUPHIN",       [[(13.5, 11), (13, 11), (13, 4), (13.5, 4)], [(-0.3, 17), (13.5, 17)]]),
    "29": ROUTES["29"][:2] + ("PIER 70 TO 33RD-DICKINSON", ROUTES["29"][3]),
    "40": ("#a98bff", 0.0,  "CONSHOHOCKEN TO 2ND-LOMBARD", [[(-0.3, -6), (12, -6), (12, -6.3)]]),
    "45": ("#45d6d6", 0.0,  "BROAD-OREGON TO 12TH-VINE",      [[(2, -6.3), (2, 17), (3, 17)], [(3, 17), (3, 6), (4, 4), (3, 4), (3, -6.3)]]),
    "47": ("#ffd23c", 0.0,  "WHITMAN PLAZA TO 5TH-GODFREY",   [[(6, -6.3), (6, 17), (9, 17), (9, 17.3)], [(9, 17), (7, 17), (7, -6.3)]]),
    "57": ("#4da3ff", -0.07, "WHITMAN PLAZA TO FERN ROCK",    [[(10, -6.3), (10, 0), (11.5, 0), (11, 3), (11, 5), (10.5, 6), (10.5, 9), (10, 10), (10, 17.3)],
                                                               [(10, 17), (12, 17), (12, 11), (10, 11), (10, 10)], [(11, 5), (11, -6.3)]]),
    "63": ("#ff8fc0", 0.07, "OVERBROOK TO FOOD CENTER",       [[(-0.3, 17), (13.5, 17)]]),
    "64": ROUTES["64"], "79": ROUTES["79"],
}
KEY_TALL = ["4", "7", "29", "40", "45", "47", "57", "63", "64", "79"]   # the routes shown on the tall map; cut this list to show fewer
# The printed poster's colours for this layout: fully saturated, because paler tints print washed out.
VIVID = {"4": "#ff8a00", "7": "#ffffff", "29": "#ff2d1a", "40": "#9a3dff", "45": "#00c8dc",
         "47": "#ffd500", "57": "#1f7fff", "63": "#ff5fa8", "64": "#e81fd0", "79": "#2fd14a"}
ROUTES_TALL = {k: (VIVID[k],) + tuple(ROUTES_TALL[k][1:]) for k in KEY_TALL}
def routes(): return ROUTES_TALL if (RN or RS) else ROUTES
# Lanes for the tall map: where routes share a street each gets its own lane, so the lines sit side by side.
# rows: sideways shift (in, + = south) on that east-west street; cols: shift (+ = east) on that north-south street.
LANES = {"7": dict(rows={17: -0.1, 11: -0.05, 4: -0.05}, cols={13: -0.05}), "63": dict(rows={17: 0.1}), "64": dict(rows={0: 0.05, 4: 0.05}),
         "57": dict(rows={0: -0.05, 11: -0.05}), "79": dict(rows={11: 0.05}), "29": dict(cols={13: 0.05})}
def lane_at(rid, c, r):
    """Lane shift (dx, dy) in inches for a disc or arrow sitting on a street at (col, row)."""
    L = LANES.get(rid, {})
    return (L.get("cols", {}).get(c, 0.0) if r != int(r) or c == int(c) and r not in L.get("rows", {}) else 0.0,
            L.get("rows", {}).get(r, 0.0) if r == int(r) else 0.0)
def lane_path(rid, path):
    """The path in inches with each street segment moved into its lane and the corners kept square."""
    L = LANES.get(rid, {}); segs = list(zip(path, path[1:]))
    def shift(seg):
        (c0, r0), (c1, r1) = seg
        if r0 == r1: return (None, L.get("rows", {}).get(r0, 0.0))     # east-west: moves in y
        if c0 == c1: return (L.get("cols", {}).get(c0, 0.0), None)     # north-south: moves in x
        return (None, None)
    out = []
    for i, (c, r) in enumerate(path):
        dx = dy = None
        for seg in segs[max(i - 1, 0):i + 1]:
            sx, sy = shift(seg)
            dx = sx if sx is not None else dx; dy = sy if sy is not None else dy
        out.append((gx(c) + (dx or 0.0), gy(r) + (dy or 0.0)))
    return out
# Extra number discs and one-way arrows for the tall map.
BULLETS_TALL = {"4": [(0, -3.5), (0, 14.5)], "45": [(2, -3.5), (3, 14.5)], "47": [(6, -3.5), (7, 14.5)], "57": [(10, -3.5), (11, -3.5), (10, 14.5), (12, 14.5)],
                "40": [(4.5, -6), (8.5, -6)], "63": [(4.5, 17), (11.5, 17)], "7": [(1.5, 17)]}
ARROWS_TALL = [("57", 10, -1.5, 90), ("57", 11, -1.5, 270), ("57", 10, 12.5, 90), ("57", 12, 12.5, 270),
               ("45", 2, -1.5, 90), ("45", 3, -1.5, 270), ("47", 6, -1.5, 90), ("47", 7, -1.5, 270), ("40", 5.5, -6, 0)]

def on_route(col, row):
    """True if a route line passes through this street position."""
    for _, _, _, paths in routes().values():
        for path in paths:
            for (c0, r0), (c1, r1) in zip(path, path[1:]):
                vc, vr = c1 - c0, r1 - r0
                t = ((col - c0) * vc + (row - r0) * vr) / (vc * vc + vr * vr)
                t = min(1.0, max(0.0, t))
                if math.hypot(col - (c0 + t * vc), row - (r0 + t * vr)) < 0.02: return True
    return False

def gx(col): return X0 + PITCH * col
def gy(row): return Y0 + PITCH_Y * row

c = None      # current canvas
PAGE_H = H_IN # current page height, inches
def P(x, y): return x * 72, (PAGE_H - y) * 72
def line(pts, color, width, alpha=1.0, off=0.0):
    c.setStrokeColor(HexColor(color)); c.setStrokeAlpha(alpha); c.setLineWidth(width * 72)
    c.setLineJoin(1); c.setLineCap(1)
    p = c.beginPath()
    for i, (x, y) in enumerate(pts):
        px, py = P(x + off, y + off)
        (p.moveTo if i == 0 else p.lineTo)(px, py)
    c.drawPath(p, stroke=1, fill=0); c.setStrokeAlpha(1)
def circle(x, y, d, fill=None, stroke=None, width=0.0, alpha=1.0):
    px, py = P(x, y)
    if fill: c.setFillColor(HexColor(fill))
    if stroke: c.setStrokeColor(HexColor(stroke)); c.setLineWidth(width * 72)
    c.setFillAlpha(alpha); c.setStrokeAlpha(alpha)
    c.circle(px, py, d * 36, stroke=1 if stroke else 0, fill=1 if fill else 0)
    c.setFillAlpha(1); c.setStrokeAlpha(1)
def text(x, y, s, size, weight="semi", color=None, align="l", space=0.0, rot=0.0, alpha=1.0):
    font = T["f_" + weight]; size = size * T["fscale"]
    px, py = P(x, y)
    c.saveState(); c.translate(px, py); c.rotate(rot)
    c.setFillColor(HexColor(color or T["text"])); c.setFillAlpha(alpha)
    w = pdfmetrics.stringWidth(s, font, size) + space * max(len(s) - 1, 0)
    t = c.beginText(); t.setFont(font, size); t.setCharSpace(space)
    t.setTextOrigin({"l": 0, "c": -w / 2, "r": -w}[align], 0); t.textOut(s); c.drawText(t)
    c.restoreState()
def box(x, y, w, h, fill, stroke=None, width=0.0):
    px, py = P(x, y + h)
    c.setFillColor(HexColor(fill))
    if stroke: c.setStrokeColor(HexColor(stroke)); c.setLineWidth(width * 72)
    c.rect(px, py, w * 72, h * 72, stroke=1 if stroke else 0, fill=1)
def arrow(x, y, deg, color, size=1.0):
    px, py = P(x, y)
    c.saveState(); c.translate(px, py); c.rotate(-deg); c.setFillColor(HexColor(color))
    if T["casing"]: c.setStrokeColor(HexColor(T["casing"])); c.setLineWidth(1.2)
    p = c.beginPath(); p.moveTo(13 * size, 0); p.lineTo(-7 * size, 9 * size); p.lineTo(-7 * size, -9 * size); p.close()
    c.drawPath(p, stroke=1 if T["casing"] else 0, fill=1); c.restoreState()
def bullet(x, y, rid, color):
    circle(x, y, 0.44, fill=color, stroke="#0b1815", width=0.015)
    text(x, y + 0.075, rid, 15, "bold", "#0b1815", "c")
def plate(x, y, w):
    """A label plate: brass-edged card in the classic look, engraved plate with two screws otherwise."""
    box(x, y - LABEL_H / 2, w, LABEL_H, T["plate"], T["plate_edge"], 0.03)
    if T["plain"]:
        for sx in (x + 0.14, x + w - 0.14): circle(sx, y, 0.07, fill=T["plate_text"], alpha=0.55)
def key_label(x, y, rid):
    plate(x, y, KEY_W)
    if not rid: return
    text(x + KEY_W / 2, y + 0.125, "ROUTE " + rid, 25, "bold", T["plate_text"], "c", space=2)
def count_label(x, y, label):
    plate(x, y, COUNT_W)
    if label:
        s = label.replace("  ·  ", "     ") if T["plain"] else label
        text(x + (0.4 if T["plain"] else 0.2), y + 0.1, s, 17, "bold", T["plate_text"], space=1)
def slot(x, y, w):
    box(x, y - LABEL_H / 2, w, LABEL_H, T["slot"], T["slot_edge"], 0.015)

# Arrivals table: one row per route. The two directions sit either side and count in towards DUE in the middle.
# route, (direction letter, name, nearest stop) for the left side, the same for the right side
CONVERGE = [("29", ("E", "EAST", "MORRIS & 5TH"), ("W", "WEST", "TASKER & 5TH")),
            ("57", ("N", "NORTH", "MOYAMENSING & MORRIS"), ("S", "SOUTH", "MOYAMENSING & MORRIS")),
            ("47", ("N", "NORTH", "7TH & MORRIS"), ("S", "SOUTH", "8TH & MORRIS")),
            ("79", ("E", "EAST", "SNYDER & 5TH"), ("W", "WEST", "SNYDER & 5TH")),
            ("7",  ("N", "NORTH", "FRONT & MORRIS"), ("S", "SOUTH", "WATER & MORRIS")),
            ("45", ("N", "NORTH", "11TH & MORRIS"), ("S", "SOUTH", "12TH & MORRIS")),
            ("64", ("E", "EAST", "WASHINGTON & 5TH"), ("W", "WEST", "WASHINGTON & 5TH")),
            ("4",  ("N", "NORTH", "BROAD & MORRIS"), ("S", "SOUTH", "BROAD & MORRIS"))]
CONVERGE_STEPS = ["20+", "15", "10", "6", "3", "DUE"]      # outermost lamp first
BOTTOM = "table"          # "table": route key plus countdown rows; "converge": the arrivals table above
CV = dict(top=22.25, head=23.05, row0=23.75, pitch=1.4, mid=12.0, gap=0.6, step=1.2, plate_w=2.8, plate_h=0.6, detour_x=1.3)

def converge_plate(x, y, rid, side, with_routes):
    w, h = CV["plate_w"], CV["plate_h"]
    if not with_routes:
        box(x, y - h / 2, w, h, T["slot"], T["slot_edge"], 0.015); return
    box(x, y - h / 2, w, h, T["plate"], T["plate_edge"], 0.03)
    box(x + (0.06 if side == "L" else w - 0.2), y - h / 2 + 0.06, 0.14, h - 0.12, ROUTES[rid][0])   # route colour
    tx = x + (0.32 if side == "L" else 0.14)
    d = next(r for r in CONVERGE if r[0] == rid)[1 if side == "L" else 2]
    text(tx, y + 0.02, f"{rid} {d[1]}", 17, "bold", T["plate_text"], space=1)
    text(tx, y + 0.2, d[2], 9, "semi", T["plate_text"], space=0.6)

def converge_table(hole, with_routes):
    line([(1.0, CV["top"]), (23.0, CV["top"])], T["accent"], 0.02)
    xs = {"L": [CV["mid"] - CV["gap"] - CV["step"] * (5 - k) for k in range(6)],     # 20+ ... DUE, left to right
          "R": [CV["mid"] + CV["gap"] + CV["step"] * (5 - k) for k in range(6)]}     # 20+ ... DUE, right to left
    for side in "LR":
        for k, s in enumerate(CONVERGE_STEPS[:-1]): text(xs[side][k], CV["head"], s, 26, "bold", align="c", space=1)
    text(CV["mid"], CV["head"], "DUE", 26, "bold", align="c", space=1)
    text(CV["detour_x"], CV["head"] - 0.03, "DETOUR", 11, "semi", align="c", space=1.2)
    for r, (rid, left, right) in enumerate(CONVERGE):
        y = CV["row0"] + CV["pitch"] * r
        hole(CV["detour_x"], y, {"role": "detour", "route": rid, "trow": r}, T["accent"], 0.02, 1.0)
        converge_plate(1.9, y, rid, "L", with_routes)
        converge_plate(24 - 1.9 - CV["plate_w"], y, rid, "R", with_routes)
        for side, d in (("L", left), ("R", right)):
            for k, s in enumerate(CONVERGE_STEPS):
                hole(xs[side][k], y, {"role": "countdown", "route": rid, "dir": d[0], "stop": d[2], "step": s, "trow": r})

def board(filename, with_routes):
    """Draw the 24 x 30 sheet in the current theme. Returns the lamp list."""
    global c, PAGE_H
    PAGE_H = H_IN
    c = canvas.Canvas(filename, pagesize=(W_IN * 72, H_IN * 72))
    c.setTitle("South Philadelphia bus lamp board, 24 x 30 in" + (" (placement guide)" if with_routes else " (base sheet)"))
    lamps = []
    plain = T["plain"]
    def hole(x, y, role, ring=None, ring_w=None, ring_a=None):
        circle(x, y, 0.62, stroke=ring or T["ring"], width=ring_w or T["ring_w"], alpha=ring_a or T["ring_a"])
        circle(x, y, HOLE, fill=T["hole"])
        line([(x - 0.05, y), (x + 0.05, y)], "#eadfc2", 0.006, 0.8); line([(x, y - 0.05), (x, y + 0.05)], "#eadfc2", 0.006, 0.8)
        lamps.append({"x_in": round(x, 4), "y_in": round(y, 4), **role})

    box(0, 0, W_IN, H_IN, T["bg"])
    if plain:
        # one engraved nameplate, as on a signal-tower board
        box(1.0, 1.0, 6.6, 0.8, T["plate"])
        for sx in (1.2, 7.4): circle(sx, 1.4, 0.09, fill=T["plate_text"], alpha=0.55)
        text(4.3, 1.52, "SOUTH PHILADELPHIA DISTRICT", 21, "bold", T["plate_text"], "c", space=2)
    else:
        text(1.0, 1.45 + D["hdr"], "SOUTH PHILADELPHIA SURFACE LINES", 58, "bold", space=5)
        if T.get("logo") and SHOW_LOGO:                 # logo on a white enamel-style plate, top right
            side, pad = 1.3, 0.13               # white plate with even clear space around the logo
            x, y = 23.0 - side, 0.42 + D["hdr"]
            c.setFillColor(HexColor("#ffffff"))
            px, py = P(x, y + side)
            c.roundRect(px, py, side * 72, side * 72, 0.07 * 72, stroke=0, fill=1)
            px, py = P(x + pad, y + side - pad)
            c.drawImage(LOGO, px, py, (side - 2 * pad) * 72, (side - 2 * pad) * 72, preserveAspectRatio=True, anchor="c")
        line([(1.0, 1.95 + D["hdr"]), (23.0, 1.95 + D["hdr"])], T["accent"], 0.02)

    # streets
    sw = 0.03 if plain else 0.02
    streets = T.get("streets", True)   # False: no street lines, only lamps, names and route tape
    if streets:
        for i in range(14): line([(gx(i), gy(-RN)), (gx(i), gy(11 + RS))], T["line"], sw, T["line_a"])
        for j in range(-RN, 12 + RS): line([(gx(0), gy(j)), (gx(13), gy(j))], T["line"], sw, T["line_a"])
        moy = MOYAMENSING + ([(10 - 1.54 * RS, 11 + RS)] if RS else [])
        if RS: line([(gx(13), gy(-RN)), (gx(13), gy(11 + RS))], T["line"], sw, T["line_a"])
        pas = [(6.5 + 6.5 / 11 * RN, -RN), (0, 11)]
        line([(gx(a), gy(b)) for a, b in moy], T["line"], sw, T["line_a"])
        line([(gx(a), gy(b)) for a, b in pas], T["line"], sw, T["line_a"])
        if not RS: line([(gx(13.5), gy(6)), (gx(13.5), gy(11))], T["line"], sw, T["line_a"])
    for i, n in enumerate(COLS): text(gx(i), gy(-RN) - 0.62, n, 20, align="c", space=1, alpha=0.95)
    for j in range(-RN, 12 + RS): text(gx(0) - 0.62, gy(j) + 0.095, row_name(j), 20, align="r", space=1, alpha=0.95)
    ang = math.degrees(math.atan2(11 * PITCH, 6.5 * PITCH))
    if streets: text(gx(4.62) + 0.1, gy(3.18) + 0.1, "PASSYUNK AVE", 13, "med", space=2, rot=ang, align="c", alpha=0.95)
    text(gx(11.3) + 0.14, gy(1.5), "MOYAMENSING AVE", 13, "med", space=2, rot=math.degrees(math.atan2(3, 0.5)), align="c", alpha=0.95)
    if not RS: text(gx(13.5) + 0.2, gy(8.5), "WATER ST", 13, "med", space=2, rot=90, align="c", alpha=0.95)

    if with_routes:
        for rid, (col, off, _, paths) in routes().items():
            for p in paths:
                if RN or RS: line(lane_path(rid, p), col, 0.07); continue
                pts = [(gx(a), gy(b)) for a, b in p]
                if T["casing"]: line(pts, T["casing"], 0.1, 1.0, off)
                line(pts, col, 0.07, 1.0, off)
        tall = bool(RN or RS)
        spot = (lambda rid, c, r: (gx(c) + lane_at(rid, c, r)[0], gy(r) + lane_at(rid, c, r)[1])) if tall else \
               (lambda rid, c, r: (gx(c) + ROUTES[rid][1], gy(r) + ROUTES[rid][1]))
        for rid, cc, rr, deg in [a for a in ARROWS + (ARROWS_TALL if tall else []) if a[0] in routes()]:
            arrow(*spot(rid, cc, rr), deg, routes()[rid][0])
        for rid, pts in {k: BULLETS.get(k, []) + (BULLETS_TALL.get(k, []) if tall else []) for k in routes()}.items():
            for cc, rr in pts: bullet(*spot(rid, cc, rr), rid, routes()[rid][0])

    # street lamps: one per corner, plus four mid-block on Moyamensing
    for j in range(-RN, 12 + RS):
        for i in range(14):
            if LAYOUT == "corners" or on_route(i, j):
                hole(gx(i), gy(j), {"role": "street", "col": i, "row": j, "name": f"{COLS[i]} & {row_name(j)}"})
    for j in (6, 7, 8, 9):
        hole(gx(10.5), gy(j), {"role": "street", "col": 10.5, "row": j, "name": f"MOYAMENSING & {ROWS[j]}"})
    circle(gx(HOME[0]), gy(HOME[1]), 0.86, stroke=T["home"], width=0.05)
    if not plain: text(gx(HOME[0] + 0.5), gy(HOME[1] - 0.5) + 0.06, "HOME", 14, "bold", T["accent"], "c", space=2)

    if BOTTOM == "converge":
        converge_table(hole, with_routes)
    elif BOTTOM == "legend":
        # No arrivals table: a printed key of the eight routes, each with one lamp that lights when the route is on detour.
        ly = gy(11 + RS) + 1.0
        text(23.0, ly - 0.4, "LAMP LIT  =  ROUTE ON DETOUR", 11, "semi", align="r", space=1.5, alpha=0.9)
        for n, rid in enumerate(KEY_TALL):
            nc = 4 if len(KEY_TALL) <= 4 else 5
            x = 1.0 + (5.6 if nc == 4 else 4.45) * (n % nc); y = ly + (0.45 if nc == 4 else 0.12) + 0.85 * (n // nc)
            hole(x + 0.3, y, {"role": "detour", "slot": n, "route": rid}, T["accent"], 0.02, 1.0)
            if with_routes:
                bullet(x + 0.95, y, rid, ROUTES_TALL[rid][0])
                text(x + 1.3, y + 0.08, ROUTES_TALL[rid][2], 15 if nc == 4 else 12.5, "semi", space=0.8 if nc == 4 else 0.5)
    else:
        # route key: eight slots, each with a colour lamp and a detour lamp
        ky = D["ky"]
        for n, rid in enumerate(KEY_ORDER):
            x = 1.2 + 5.5 * (n % 4); y = ky + 0.22 + D["key_pitch"] * (n // 4)
            if with_routes and not plain: hole(x + 0.3, y, {"role": "route_key", "slot": n, "route": rid}, ROUTES[rid][0], 0.03, 1.0)
            else: hole(x + 0.3, y, {"role": "route_key", "slot": n, "route": rid})
            if with_routes: key_label(x + 0.75, y, rid)
            else: slot(x + 0.75, y, KEY_W)
            if plain: hole(x + 4.2, y, {"role": "detour", "slot": n, "route": rid})
            else: hole(x + 4.2, y, {"role": "detour", "slot": n, "route": rid}, T["accent"], 0.02, 1.0)
            text(x + 4.2, y + 0.52, "DETOUR", 12, "semi", align="c", space=1.5)

        # countdown lamps
        cy = D["cy"]
        text(9.6, cy - 0.5, "MINUTES", 15, "semi", align="r", space=2)
        if not plain: line([(1.0, cy - 0.95), (23.0, cy - 0.95)], T["accent"], 0.02)
        for k, s in enumerate(COUNT_STEPS): text(10.6 + 1.6 * k, cy - 0.47, s, 30, "bold", align="c", space=1)
        for r, label in enumerate(COUNT_ROWS):
            y = cy + D["count_pitch"] * r
            if with_routes: count_label(1.0, y, label)
            else: slot(1.0, y, COUNT_W)
            for k, s in enumerate(COUNT_STEPS):
                hole(10.6 + 1.6 * k, y, {"role": "countdown", "row": r, "label": label.replace("  ·  ", ", "), "step": s})

    c.showPage(); c.save()
    return lamps

def magnet_sheet(filename):
    """Letter-size pages of labels, discs and arrows to print on magnetic sheet."""
    global c, PAGE_H
    PAGE_H = 8.5
    c = canvas.Canvas(filename, pagesize=(11 * 72, 8.5 * 72))
    c.setTitle("Magnetic labels for the bus lamp board (print at 100%, letter landscape)")
    def head(s): text(0.5, 0.55, s, 12, "semi", "#2b2a26", space=1.5)
    head("STOP LABELS  ·  PRINT AT 100% ON MAGNETIC SHEET  ·  CUT OUT EACH PLATE  ·  BLANKS ARE SPARES")
    for r, label in enumerate(COUNT_ROWS + ["", ""]):
        count_label(0.5, 1.2 + 0.85 * r, label)
    for n, rid in enumerate(KEY_ORDER):
        for k in range(4): bullet(8.6 + 0.62 * k, 1.2 + 0.62 * n, rid, ROUTES[rid][0])
    c.showPage()
    head("ROUTE LABELS AND ARROWS  ·  PRINT AT 100% ON MAGNETIC SHEET  ·  BLANKS ARE SPARES")
    for n, rid in enumerate(KEY_ORDER + [None] * 4):
        key_label(0.5 + 3.4 * (n % 3), 1.2 + 0.85 * (n // 3), rid)
    for n, rid in enumerate(KEY_ORDER):
        for k in range(4):
            x, y = 0.75 + 0.62 * (n * 2 + k % 2), 5.2 + 0.62 * (k // 2)
            box(x - 0.25, y - 0.25, 0.5, 0.5, T["bg"])
            arrow(x, y, 0, ROUTES[rid][0], 0.9)
    text(0.5, 6.75, "ARROWS: FOUR PER ROUTE. TURN EACH ONE TO POINT THE WAY THE BUS RUNS.", 11, "med", "#2b2a26", space=1)
    c.showPage(); c.save()

def wiring_order(lamps):
    """Number the lamps in the order the LED strings are threaded ("led": 0, 1, 2 ...).

    The chain starts at the top-right corner (Front & Washington), runs through the
    street lamps keeping neighbours close together, ends at Front & Snyder, then
    goes through the two route-key rows and the six countdown rows.
    """
    def dist(a, b): return math.hypot(a["x_in"] - b["x_in"], a["y_in"] - b["y_in"])
    def snake(rows):                      # rows: lists of lamps, top to bottom
        out = []
        for n, row in enumerate(rows):
            out += sorted(row, key=lambda l: l["x_in"], reverse=(n % 2 == 0))
        return out
    street = [l for l in lamps if l["role"] == "street"]
    if LAYOUT == "corners":
        path = snake([[l for l in street if l["row"] == j] for j in range(12)])
    else:
        # Shortest route found through the street lamps, from Front & Washington to Front & Snyder.
        start = next((l for l in street if (l["col"], l["row"]) == (13, 0)), None) or min(street, key=lambda l: (l["y_in"], -l["x_in"]))
        end = next((l for l in street if (l["col"], l["row"]) == (13, 11)), None) or max(street, key=lambda l: (l["y_in"], l["x_in"]))
        rest = [l for l in street if l is not start and l is not end]
        path = [start]
        while rest:
            nxt = min(rest, key=lambda l: dist(path[-1], l)); rest.remove(nxt); path.append(nxt)
        path.append(end)
        improved = True
        while improved:                   # 2-opt: reverse a stretch whenever that shortens the chain
            improved = False
            for i in range(1, len(path) - 2):
                for j in range(i + 1, len(path) - 1):
                    before = dist(path[i - 1], path[i]) + dist(path[j], path[j + 1])
                    after = dist(path[i - 1], path[j]) + dist(path[i], path[j + 1])
                    if after < before - 1e-9:
                        path[i:j + 1] = reversed(path[i:j + 1]); improved = True
    below = [l for l in lamps if l["role"] != "street"]            # key, detour and countdown lamps, row by row
    rows = [[l for l in below if l["y_in"] == y] for y in sorted({l["y_in"] for l in below})]
    chain = path + snake(rows)
    assert len(chain) == len(lamps)
    # Lamp numbers that need an unused pixel wired in before them. On the South St to Oregon board the chain
    # starts with three: the controller sits a little way from the first hole, and those spare lamps are the slack.
    hidden = [0, 0, 0] if BOTTOM == "legend" else []
    for i, l in enumerate(chain):
        l["led"] = i
        if i: hidden += [i] * (math.ceil(dist(chain[i - 1], l) / MAX_HOP - 1e-6) - 1)
    return chain, hidden

def build(layout, themes, lamps_file, height=30, bottom="table", north=0, south=0, pitch_y=PITCH):
    global T, LAYOUT, D, H_IN, Y0, BOTTOM, RN, RS, PITCH_Y
    LAYOUT = layout; BOTTOM = bottom; RN = north; RS = south; PITCH_Y = pitch_y
    D = DIMS[height]; H_IN = D["h"]; Y0 = D["y0"] + (pitch_y * north - 0.2 if north else 0)
    for name, sub in themes:
        T = THEMES[name]
        out = os.path.join(HERE, sub); os.makedirs(out, exist_ok=True)
        board(os.path.join(out, f"bus-board-guide-24x{height}.pdf"), with_routes=True)
        lamps = board(os.path.join(out, f"bus-board-base-24x{height}.pdf"), with_routes=False)
        if bottom != "legend": magnet_sheet(os.path.join(out, "magnet-labels-letter.pdf"))   # the tall map has printed labels, no magnets
    lamps, hidden = wiring_order(lamps)
    json.dump({"sheet_in": [W_IN, H_IN], "hole_diameter_mm": 12, "layout": layout, "max_hop_in": MAX_HOP,
               "hidden_before": hidden, "lamps": lamps}, open(os.path.join(HERE, lamps_file), "w"), indent=1)
    hops = [math.hypot(a["x_in"] - b["x_in"], a["y_in"] - b["y_in"]) for a, b in zip(lamps, lamps[1:])]
    print(f"{layout}: {len(lamps)} lamps", {r: sum(1 for l in lamps if l["role"] == r) for r in ("street", "route_key", "detour", "countdown")},
          f"+ {len(hidden)} unused pixels for hops over {MAX_HOP} in (longest hop {max(hops):.1f} in) = {len(lamps) + len(hidden)} pixels")

# The earlier design, a lamp at every corner on a 24 x 30 in sheet, kept for reference.
build("corners", [("classic-no-streets", "variants/every-corner")], "variants/every-corner/lamps.json", height=30)
# The 24 x 30 in sheet, kept in case the shorter size is wanted.
build("routes", [("classic", "variants/24x30"), ("classic-no-streets", "variants/24x30/no-streets")],
      "variants/24x30/lamps.json", height=30)
# An earlier design: Washington to Snyder with a route key and six countdown rows. Kept for reference.
build("routes", [("classic", "variants/table"), ("classic-no-streets", "variants/table/no-streets")], "variants/table/lamps.json", height=36)
# An earlier proposal: the arrivals table, with every route and both directions counting in towards DUE.
build("routes", [("classic", "variants/converge"), ("classic-no-streets", "variants/converge/no-streets")],
      "variants/converge/lamps.json", height=36, bottom="converge")
# The current design: no arrivals table. The map runs from South St to Oregon Ave and the routes, colours and
# names are printed. lamps.json here is what the firmware uses.
build("routes", [("classic", "")], "lamps.json", height=36, bottom="legend", north=6, south=6, pitch_y=1.25)
