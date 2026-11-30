"""Generate the print files for the South Philadelphia bus lamp board.

Outputs (all in this folder):
  bus-board-base-24x30.pdf   The sheet to print: streets, street names, lamp
                             holes and empty label slots. No routes, so it
                             never needs reprinting when SEPTA changes them.
  magnet-labels-letter.pdf   Route labels, stop labels, route-number discs and
                             arrows to print on magnetic sheet and cut out.
  bus-board-24x30.pdf        Placement guide: the base with every route line
                             and label drawn where the magnets go.
  lamps.json                 Hole positions (inches from the sheet's top-left
                             corner) and each lamp's role, for the firmware.

To change a route, edit ROUTES / BULLETS / ARROWS / COUNT_ROWS below and run
    python3 make_board.py
Only the guide and the magnet sheet change; the base sheet stays the same.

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

W_IN, H_IN = 24.0, 30.0
PITCH = 1.5                      # inches between street lamps
X0, Y0 = 2.75, 3.3               # Broad & Washington
HOLE = 12 / 25.4                 # 12 mm lamp hole
COLS = ["BROAD", "13TH", "12TH", "11TH", "10TH", "9TH", "8TH", "7TH", "6TH", "5TH", "4TH", "3RD", "2ND", "FRONT"]
ROWS = ["WASHINGTON", "ELLSWORTH", "FEDERAL", "WHARTON", "REED", "DICKINSON", "TASKER", "MORRIS", "MOORE", "MIFFLIN", "McKEAN", "SNYDER"]
HOME = (9, 7)                    # 5th & Morris
KEY_W, COUNT_W, LABEL_H = 3.0, 7.5, 0.54   # label slot sizes, inches

BG, CREAM, BRASS, DARK, PAPER, INK, SLOT = "#1d3530", "#eadfc2", "#c9a24a", "#0b1815", "#efe5cc", "#2b2a26", "#162a26"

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
COUNT_STEPS = ["15", "12", "10", "8", "6", "4", "2", "DUE"]

def gx(col): return X0 + PITCH * col
def gy(row): return Y0 + PITCH * row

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
def text(x, y, s, size, font="BC-SemiBold", color=CREAM, align="l", space=0.0, rot=0.0, alpha=1.0):
    px, py = P(x, y)
    c.saveState(); c.translate(px, py); c.rotate(rot)
    c.setFillColor(HexColor(color)); c.setFillAlpha(alpha)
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
    p = c.beginPath(); p.moveTo(13 * size, 0); p.lineTo(-7 * size, 9 * size); p.lineTo(-7 * size, -9 * size); p.close()
    c.drawPath(p, stroke=0, fill=1); c.restoreState()
def bullet(x, y, rid, color):
    circle(x, y, 0.44, fill=color, stroke=DARK, width=0.015)
    text(x, y + 0.075, rid, 15, "BC-Bold", DARK, "c")
def key_label(x, y, rid):
    box(x, y - LABEL_H / 2, KEY_W, LABEL_H, PAPER, BRASS, 0.03)
    if rid:
        text(x + 0.13, y + 0.12, rid, 22, "BC-Bold", INK)
        text(x + 0.63, y + 0.08, ROUTES[rid][2], 10.5, "BC-SemiBold", INK, space=0.4)
def count_label(x, y, label):
    box(x, y - LABEL_H / 2, COUNT_W, LABEL_H, PAPER, BRASS, 0.03)
    if label: text(x + 0.2, y + 0.1, label, 17, "BC-Bold", INK, space=1)
def slot(x, y, w):
    box(x, y - LABEL_H / 2, w, LABEL_H, SLOT, BRASS, 0.015)

def board(filename, with_routes):
    """Draw the 24 x 30 sheet. Returns the lamp list."""
    global c, PAGE_H
    PAGE_H = H_IN
    c = canvas.Canvas(os.path.join(HERE, filename), pagesize=(W_IN * 72, H_IN * 72))
    c.setTitle("South Philadelphia bus lamp board, 24 x 30 in" + (" (placement guide)" if with_routes else " (base sheet)"))
    lamps = []
    def hole(x, y, role, ring=CREAM, ring_w=0.012, ring_a=0.55):
        circle(x, y, 0.62, stroke=ring, width=ring_w, alpha=ring_a)
        circle(x, y, HOLE, fill=DARK)
        line([(x - 0.05, y), (x + 0.05, y)], CREAM, 0.006, 0.8); line([(x, y - 0.05), (x, y + 0.05)], CREAM, 0.006, 0.8)
        lamps.append({"x_in": round(x, 4), "y_in": round(y, 4), **role})

    box(0, 0, W_IN, H_IN, BG)
    text(1.0, 1.45, "SOUTH PHILADELPHIA SURFACE LINES", 58, "BC-Bold", space=5)
    text(1.0, 2.0, "VEHICLE POSITION BOARD  ·  DISTRICT 5TH & MORRIS", 22, "BC-Medium", BRASS, space=4)
    line([(1.0, 2.3), (23.0, 2.3)], BRASS, 0.02)

    # streets
    for i in range(14): line([(gx(i), gy(0)), (gx(i), gy(11))], CREAM, 0.02, 0.5)
    for j in range(12): line([(gx(0), gy(j)), (gx(13), gy(j))], CREAM, 0.02, 0.5)
    line([(gx(a), gy(b)) for a, b in MOYAMENSING], CREAM, 0.02, 0.5)
    line([(gx(a), gy(b)) for a, b in PASSYUNK], CREAM, 0.02, 0.5)
    line([(gx(13.5), gy(6)), (gx(13.5), gy(11))], CREAM, 0.02, 0.5)
    for i, n in enumerate(COLS): text(gx(i), gy(0) - 0.62, n, 15, align="c", space=1, alpha=0.9)
    for j, n in enumerate(ROWS): text(gx(0) - 0.62, gy(j) + 0.07, n, 15, align="r", space=1, alpha=0.9)
    ang = math.degrees(math.atan2(11 * PITCH, 6.5 * PITCH))
    text(gx(4.62) + 0.1, gy(3.18) + 0.1, "PASSYUNK AVE", 13, "BC-Medium", space=2, rot=ang, align="c", alpha=0.9)
    text(gx(11.3) + 0.14, gy(1.5), "MOYAMENSING AVE", 13, "BC-Medium", space=2, rot=math.degrees(math.atan2(3, 0.5)), align="c", alpha=0.9)
    text(gx(13.5) + 0.2, gy(8.5), "WATER ST", 13, "BC-Medium", space=2, rot=90, align="c", alpha=0.9)

    if with_routes:
        for rid, (col, off, _, paths) in ROUTES.items():
            for p in paths: line([(gx(a), gy(b)) for a, b in p], col, 0.07, 1.0, off)
        for rid, cc, rr, deg in ARROWS:
            arrow(gx(cc) + ROUTES[rid][1], gy(rr) + ROUTES[rid][1], deg, ROUTES[rid][0])
        for rid, pts in BULLETS.items():
            for cc, rr in pts: bullet(gx(cc) + ROUTES[rid][1], gy(rr) + ROUTES[rid][1], rid, ROUTES[rid][0])

    # street lamps: one per corner, plus four mid-block on Moyamensing
    for j in range(12):
        for i in range(14):
            hole(gx(i), gy(j), {"role": "street", "col": i, "row": j, "name": f"{COLS[i]} & {ROWS[j]}"})
    for j in (6, 7, 8, 9):
        hole(gx(10.5), gy(j), {"role": "street", "col": 10.5, "row": j, "name": f"MOYAMENSING & {ROWS[j]}"})
    circle(gx(HOME[0]), gy(HOME[1]), 0.86, stroke=BRASS, width=0.05)
    text(gx(HOME[0] + 0.5), gy(HOME[1] - 0.5) + 0.06, "HOME", 14, "BC-Bold", BRASS, "c", space=2)

    # route key: eight slots, each with a colour lamp and a detour lamp
    ky = 21.25
    text(1.0, ky - 0.45, "ROUTES", 16, "BC-SemiBold", BRASS, space=4)
    text(23.0, ky - 0.45, "KEY LAMP SHOWS THE ROUTE COLOUR  ·  AMBER LAMP = DETOUR REPORTED", 13, "BC-Medium", CREAM, "r", space=2, alpha=0.9)
    for n, rid in enumerate(KEY_ORDER):
        x = 1.2 + 5.5 * (n % 4); y = ky + 0.22 + 0.9 * (n // 4)
        hole(x + 0.3, y, {"role": "route_key", "slot": n, "route": rid},
             ring=ROUTES[rid][0] if with_routes else CREAM, ring_w=0.03 if with_routes else 0.02, ring_a=1.0 if with_routes else 0.7)
        if with_routes: key_label(x + 0.75, y, rid)
        else: slot(x + 0.75, y, KEY_W)
        hole(x + 4.2, y, {"role": "detour", "slot": n, "route": rid}, ring=BRASS, ring_w=0.02, ring_a=1.0)
        text(x + 4.2, y + 0.5, "DETOUR", 9.5, "BC-SemiBold", CREAM, "c", space=1.5)

    # countdown lamps
    cy = 24.45
    line([(1.0, cy - 0.95), (23.0, cy - 0.95)], BRASS, 0.02)
    text(1.0, cy - 0.5, "MINUTES TO NEXT BUS", 16, "BC-SemiBold", BRASS, space=4)
    for k, s in enumerate(COUNT_STEPS): text(10.6 + 1.6 * k, cy - 0.5, s, 20, "BC-Bold", CREAM, "c", space=1)
    for r, label in enumerate(COUNT_ROWS):
        y = cy + 0.85 * r
        if with_routes: count_label(1.0, y, label)
        else: slot(1.0, y, COUNT_W)
        for k, s in enumerate(COUNT_STEPS):
            hole(10.6 + 1.6 * k, y, {"role": "countdown", "row": r, "label": label.replace("  ·  ", ", "), "step": s})

    text(1.0, 29.35, "LAMP LIT = BUS   ·   LAMP COLOUR = ROUTE   ·   BRASS RING = HOME", 13, "BC-Medium", CREAM, space=2, alpha=0.9)
    if with_routes:
        text(23.0, 29.35, "PLACEMENT GUIDE  ·  ROUTES PER SEPTA SCHEDULE DATA, NOVEMBER 2026", 13, "BC-Medium", BRASS, "r", space=2)
    c.showPage(); c.save()
    return lamps

def magnet_sheet(filename):
    """Letter-size pages of labels, discs and arrows to print on magnetic sheet."""
    global c, PAGE_H
    PAGE_H = 8.5
    c = canvas.Canvas(os.path.join(HERE, filename), pagesize=(11 * 72, 8.5 * 72))
    c.setTitle("Magnetic labels for the bus lamp board (print at 100%, letter landscape)")
    def head(s): text(0.5, 0.55, s, 12, "BC-SemiBold", INK, space=1.5)
    # page 1: stop labels
    head("STOP LABELS  ·  PRINT AT 100% ON MAGNETIC SHEET  ·  CUT ALONG THE BRASS BORDERS  ·  BLANKS ARE SPARES")
    for r, label in enumerate(COUNT_ROWS + ["", ""]):
        count_label(0.5, 1.2 + 0.85 * r, label)
    # route discs down the right-hand side
    for n, rid in enumerate(KEY_ORDER):
        for k in range(4): bullet(8.6 + 0.62 * k, 1.2 + 0.62 * n, rid, ROUTES[rid][0])
    c.showPage()
    # page 2: route labels and arrows
    head("ROUTE LABELS AND ARROWS  ·  PRINT AT 100% ON MAGNETIC SHEET  ·  BLANKS ARE SPARES")
    for n, rid in enumerate(KEY_ORDER + [None] * 4):
        key_label(0.5 + 3.4 * (n % 3), 1.2 + 0.85 * (n // 3), rid)
    for n, rid in enumerate(KEY_ORDER):
        for k in range(4):
            x, y = 0.75 + 0.62 * (n * 2 + k % 2), 5.2 + 0.62 * (k // 2)
            box(x - 0.25, y - 0.25, 0.5, 0.5, BG)
            arrow(x, y, 0, ROUTES[rid][0], 0.9)
    text(0.5, 6.75, "ARROWS: FOUR PER ROUTE. TURN EACH ONE TO POINT THE WAY THE BUS RUNS.", 11, "BC-Medium", INK, space=1)
    c.showPage(); c.save()

board("bus-board-24x30.pdf", with_routes=True)
lamps = board("bus-board-base-24x30.pdf", with_routes=False)
magnet_sheet("magnet-labels-letter.pdf")
json.dump({"sheet_in": [W_IN, H_IN], "hole_diameter_mm": 12, "lamps": lamps},
          open(os.path.join(HERE, "lamps.json"), "w"), indent=1)
print("lamps:", len(lamps), {r: sum(1 for l in lamps if l["role"] == r) for r in ("street", "route_key", "detour", "countdown")})
