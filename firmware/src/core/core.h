// Board logic with no hardware dependencies, so it can be tested on a computer.
//
//   bus position (lon/lat)  ->  street grid position  ->  nearest lamp
//   tracker: which lamp each bus is at, and the dim "tail" lamp it just left
//   detours: whether a SEPTA detour notice is about streets on the board
#pragma once
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "board_data.h"

namespace board {

struct Pt { float c, r; };             // street grid: column (Broad=0..Front=13), row (South St=-6, Washington=0, Oregon=17)
struct Color { uint8_t r, g, b; };

inline Color scale(Color x, uint8_t level) {   // level 0..255
  return {uint8_t((x.r * level + 127) / 255), uint8_t((x.g * level + 127) / 255), uint8_t((x.b * level + 127) / 255)};   // rounded, so dim colours keep their hue
}

// ---------- position -> grid ----------

inline Pt lonLatToGrid(double lon, double lat) {
  return {float(lon * AFFINE[0][0] + lat * AFFINE[0][1] + AFFINE[0][2]),
          float(lon * AFFINE[1][0] + lat * AFFINE[1][1] + AFFINE[1][2])};
}

// Washington Ave is not parallel to the rest of the grid: it closes in on
// Ellsworth St towards the river. This is where it sits, in fitted rows.
inline float washingtonRow(float c) {
  static const Pt k[] = {{-0.7f, -0.13f}, {3.0f, -0.24f}, {9.9f, 0.86f}, {13.1f, 0.78f}};
  if (c <= k[0].c) return k[0].r;
  for (int i = 1; i < 4; i++)
    if (c <= k[i].c) return k[i - 1].r + (k[i].r - k[i - 1].r) * (c - k[i - 1].c) / (k[i].c - k[i - 1].c);
  return k[3].r;
}

// Raw row of the i-th east-west street (0 = the board's top row) at a column.
inline float streetRow(int i, float c) {
  if (i == WASHINGTON_INDEX) return washingtonRow(c);
  c = c < -1 ? -1 : c > 14 ? 14 : c;
  return ROW_FIT[i].a + ROW_FIT[i].b * c;
}

// The board draws the streets evenly spaced; on the ground they are not. Find the two streets a
// position lies between and place it the same share of the way between their rows on the board.
inline Pt rectify(Pt p) {
  float prev = streetRow(0, p.c);
  if (p.r <= prev) return {p.c, FIRST_ROW + (p.r - prev)};
  for (int i = 1; i < NUM_ROWS; i++) {
    float next = streetRow(i, p.c);
    if (next < prev + 0.05f) next = prev + 0.05f;
    if (p.r <= next) return {p.c, FIRST_ROW + i - 1 + (p.r - prev) / (next - prev)};
    prev = next;
  }
  return {p.c, FIRST_ROW + NUM_ROWS - 1 + (p.r - prev)};
}

// A zone pins buses of one route to a street where position alone is ambiguous
// (Washington vs Ellsworth, Moyamensing vs 3rd/4th). NAN means "leave as is".
struct Zone {
  std::string route;
  char dir;                      // 'N','S','E','W', or 0 for either direction
  float c0, c1, r0, r1;
  float toCol, toRow;
};

inline Pt applyZones(Pt p, const std::string& route, char dir, const std::vector<Zone>& zones) {
  for (const Zone& z : zones) {
    if (z.route != route || (z.dir && z.dir != dir)) continue;
    if (p.c < z.c0 || p.c > z.c1 || p.r < z.r0 || p.r > z.r1) continue;
    if (!std::isnan(z.toCol)) p.c = z.toCol;
    if (!std::isnan(z.toRow)) p.r = z.toRow;
  }
  return p;
}

inline Pt busToGrid(double lon, double lat, const std::string& route, char dir, const std::vector<Zone>& zones) {
  return applyZones(rectify(lonLatToGrid(lon, lat)), route, dir, zones);
}

// Index into STREET_LAMPS of the nearest lamp, or -1 if the point is off the board.
inline int snapToLamp(Pt p) {
  if (p.c > 13.0f && p.c <= 13.75f) p.c = 13.0f;      // Water St, a block east of Front
  // More than half a block beyond the map (Lombard St, Columbus Blvd, west of Broad): not shown.
  if (p.c < -0.5f || p.c > 13.5f || p.r < FIRST_ROW - 0.5f || p.r > FIRST_ROW + NUM_ROWS - 0.5f) return -1;
  int best = -1; float bestD = SNAP_RADIUS * SNAP_RADIUS;
  for (int i = 0; i < NUM_STREET; i++) {
    float dc = p.c - STREET_LAMPS[i].col, dr = p.r - STREET_LAMPS[i].row;
    float d = dc * dc + dr * dr;
    if (d < bestD) { bestD = d; best = i; }
  }
  return best;
}

// ---------- tracker: lamps and tails ----------

// Where each route runs on the board (the lines printed on the poster), as straight stretches in street grid units.
// twoWay marks stretches where the route's buses run both ways along the same street, so a bus lamp alone does not
// say which way it is going; elsewhere the route is a one-way pair (7th/8th, 11th/12th, Tasker/Morris ...) and the
// stretch is written in the direction the buses drive it, from (c0, r0) to (c1, r1).
struct Stretch { const char* route; float c0, r0, c1, r1; bool twoWay; };
constexpr Stretch ROUTE_PATH[] = {
  {"4", 0, -6, 0, 17, true},
  {"7", 13, 4, 13, 11, true}, {"7", 0, 17, 13, 17, true},
  {"29", 0, 7, 13, 7, false}, {"29", 13, 7, 13, 6, false}, {"29", 13, 6, 0, 6, false},
  {"40", 0, -6, 12, -6, false},
  {"45", 2, -6, 2, 17, false}, {"45", 2, 17, 3, 17, false}, {"45", 3, 17, 3, 6, false}, {"45", 3, 6, 4, 4, false},
  {"45", 4, 4, 3, 4, false}, {"45", 3, 4, 3, -6, false},
  {"47", 6, -6, 6, 17, false}, {"47", 6, 17, 7, 17, false}, {"47", 7, 17, 9, 17, true}, {"47", 7, 17, 7, -6, false},
  {"57", 10, -6, 10, 0, false}, {"57", 10, 0, 11, 0, false}, {"57", 11, 0, 11, -6, false},
  {"57", 11, 0, 11, 5, true}, {"57", 11, 5, 10.5f, 6, true}, {"57", 10.5f, 6, 10.5f, 9, true}, {"57", 10.5f, 9, 10, 10, true},
  {"57", 10, 10, 10, 17, false}, {"57", 10, 17, 12, 17, false}, {"57", 12, 17, 12, 11, false}, {"57", 12, 11, 10, 11, false},
  {"63", 0, 17, 13, 17, true},
  {"64", 0, 0, 13, 0, true}, {"64", 13, 0, 13, 4, true},
  {"79", 0, 11, 13, 11, true},
};
// Is this lamp on the route's printed line? With twoWayOnly, only on a stretch where it runs both ways.
inline bool onRouteSlow(uint8_t slot, int lamp, bool twoWayOnly);
// Looked up thousands of times per update, so worked out once and kept: bit 0 = on the route, bit 1 = on a two-way stretch.
inline bool onRoute(uint8_t slot, int lamp, bool twoWayOnly = false) {
  struct Table { uint8_t bits[NUM_SLOTS][NUM_STREET]; Table() {
    for (int s = 0; s < NUM_SLOTS; s++) for (int l = 0; l < NUM_STREET; l++)
      bits[s][l] = (onRouteSlow(s, l, false) ? 1 : 0) | (onRouteSlow(s, l, true) ? 2 : 0);
  } };
  static const Table table;
  if (slot >= NUM_SLOTS || lamp < 0 || lamp >= NUM_STREET) return false;
  return table.bits[slot][lamp] & (twoWayOnly ? 2 : 1);
}
inline bool onRouteSlow(uint8_t slot, int lamp, bool twoWayOnly) {
  if (slot >= NUM_SLOTS || lamp < 0) return false;
  float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
  for (const Stretch& w : ROUTE_PATH) {
    if ((twoWayOnly && !w.twoWay) || std::string(w.route) != SLOT_ROUTE[slot]) continue;
    float vc = w.c1 - w.c0, vr = w.r1 - w.r0, t = ((c - w.c0) * vc + (r - w.r0) * vr) / (vc * vc + vr * vr);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float dc = c - (w.c0 + t * vc), dr = r - (w.r0 + t * vr);
    if (dc * dc + dr * dr < 0.3f * 0.3f) return true;
  }
  return false;
}
// The way buses drive through this lamp where the route is one-way: a unit vector, or false where the route runs
// both ways here, the lamp is off the route, or two one-way stretches cross and disagree.
inline bool travelWay(uint8_t slot, int lamp, float& oc, float& orr) {
  if (slot >= NUM_SLOTS || lamp < 0) return false;
  float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
  int found = 0;
  for (const Stretch& w : ROUTE_PATH) {
    if (std::string(w.route) != SLOT_ROUTE[slot]) continue;
    float vc = w.c1 - w.c0, vr = w.r1 - w.r0, len = std::sqrt(vc * vc + vr * vr), t = ((c - w.c0) * vc + (r - w.r0) * vr) / (len * len);
    if (t < -0.02f || t > 1.02f) continue;
    float dc = c - (w.c0 + t * vc), dr = r - (w.r0 + t * vr);
    if (dc * dc + dr * dr >= 0.3f * 0.3f) continue;
    if (w.twoWay) return false;
    if (t * len > len - 0.1f) continue;            // at the very end of a stretch: the stretch that starts here decides
    float uc = vc / len, ur = vr / len;
    if (found && uc * oc + ur * orr < 0.9f) return false;
    oc = uc; orr = ur; found++;
  }
  return found > 0;
}
inline bool twoWayAt(uint8_t slot, int lamp) { return onRoute(slot, lamp, true); }
inline int lampExactly(float c, float r) {
  for (int i = 0; i < NUM_STREET; i++)
    if (std::fabs(STREET_LAMPS[i].col - c) < 0.1f && std::fabs(STREET_LAMPS[i].row - r) < 0.1f) return i;
  return -1;
}

constexpr float LEAD_REACH = 3.5f;   // blocks; how far ahead of a bus its dim lamp may be

struct Vehicle {
  std::string id;
  uint8_t slot;                  // route's key slot (index into the colour table)
  char dir;                      // SEPTA's label for the trip: 'N','S','E','W' or 0
  Pt pos;                        // grid position, after rectify and zones
  char heading = 0;              // which way the bus is actually pointing, if known (63 is "southbound" along Oregon Ave)
  int16_t nextLamp = -1;         // lamp at the bus's next stop, if SEPTA named one that is on the board
};

class Tracker {
 public:
  // Replace everything known about one route with a fresh list of its buses.
  void update(uint8_t slot, const std::vector<Vehicle>& buses, uint32_t nowMs) {
    for (const Vehicle& v : buses) {
      int lamp = snapToLamp(v.pos);
      Seen& s = seen_[v.id];
      if (s.lamp != lamp) {
        s.from = s.lamp >= 0 && lamp >= 0 && near(s.lamp, lamp) ? s.lamp : -1;  // the corner it was seen leaving, if any
        if (s.from >= 0) s.tail = s.lamp;   // the corner it just left
        else s.tail = lamp >= 0 ? lampBehind(lamp, v.heading ? v.heading : v.dir) : -1;               // first sighting: infer from heading
        s.lamp = lamp;
      }
      // The lamp ahead is always the very next corner along the bus's own route. SEPTA's next stop only says which
      // way that is (it can be two corners on, round a turn, or on a detour a stop the bus is skipping), and where
      // it says nothing believable the way the bus points decides.
      char way = v.heading ? v.heading : v.dir;
      float wc = way == 'E' ? 1 : way == 'W' ? -1 : 0, wr = way == 'S' ? 1 : way == 'N' ? -1 : 0;
      bool nextOk = v.nextLamp >= 0 && v.nextLamp != lamp && onRoute(slot, v.nextLamp);
      if (nextOk) {
        float dc = STREET_LAMPS[v.nextLamp].col - v.pos.c, dr = STREET_LAMPS[v.nextLamp].row - v.pos.r;
        nextOk = dc * dc + dr * dr <= LEAD_REACH * LEAD_REACH && (!way || dc * wc + dr * wr > -0.6f);   // near, and not behind the bus
      }
      s.lead = -1;
      if (lamp >= 0) {
        bool mine = onRoute(slot, lamp);
        if (!mine || !twoWayOnly || twoWayAt(slot, lamp)) {
          // Which way is "ahead"? Tried in turn until one of them finds a corner:
          //   1. towards SEPTA's next stop   2. the way the route runs here, where it is one-way
          //   3. the way the bus points      4. SEPTA's label for the trip (northbound ...)
          //   5. the way it was last seen moving   6. a next stop that looked to be behind it
          // A bus on its own line only looks along that line; a detoured bus may take any lamp.
          float hint[6][2]; int hints = 0;
          auto add = [&](float c, float r) { if (c != 0 || r != 0) { hint[hints][0] = c; hint[hints][1] = r; hints++; } };
          // SEPTA's next stop often lags a corner behind the bus. A stop back where the bus came from, or behind the
          // way it points, is not ahead of it, so it is ignored and the bus is taken to carry on the way it was moving.
          float mc = 0, mr = 0, bc = 0, br = 0;
          if (s.from >= 0) { mc = STREET_LAMPS[lamp].col - STREET_LAMPS[s.from].col; mr = STREET_LAMPS[lamp].row - STREET_LAMPS[s.from].row; }
          if (mine ? nextOk : (v.nextLamp >= 0 && v.nextLamp != lamp)) {
            float nc = STREET_LAMPS[v.nextLamp].col - STREET_LAMPS[lamp].col, nr = STREET_LAMPS[v.nextLamp].row - STREET_LAMPS[lamp].row;
            float nl = std::sqrt(nc * nc + nr * nr), ml = std::sqrt(mc * mc + mr * mr);
            bool back = mine && ((ml > 0 && (nc * mc + nr * mr) / (nl * ml) < -0.5f) || (way && (nc * wc + nr * wr) / nl < -0.5f));
            if (!back) add(nc, nr); else { bc = nc; br = nr; }
          }
          float oc = 0, orr = 0;
          if (travelWay(slot, lamp, oc, orr)) add(oc, orr);
          add(wc, wr);
          add(v.dir == 'E' ? 1 : v.dir == 'W' ? -1 : 0, v.dir == 'S' ? 1 : v.dir == 'N' ? -1 : 0);
          if (mine) add(mc, mr);
          add(bc, br);                                       // last resort: a bus at the end of its line does turn back
          for (int h = 0; h < hints && s.lead < 0; h++) {
            float tc = hint[h][0], tr = hint[h][1], tl = std::sqrt(tc * tc + tr * tr), best = 0.4f;
            for (int j = 0; j < NUM_STREET; j++) {
              if (j == lamp || (mine && !onRoute(slot, j))) continue;
              float dc = STREET_LAMPS[j].col - STREET_LAMPS[lamp].col, dr = STREET_LAMPS[j].row - STREET_LAMPS[lamp].row;
              float len = std::sqrt(dc * dc + dr * dr);
              if (len > (mine ? 2.3f : 1.6f)) continue;       // along its own line a diagonal can skip a row (Passyunk between 11th and 10th)
              float score = (dc * tc + dr * tr) / (len * tl) - 0.1f * len;   // best aligned, nearer first
              if (score > best) { best = score; s.lead = j; }
            }
          }
        }
      } else if (nextOk) {
        // A bus with no lamp of its own shows a lamp ahead only where it is about to appear: on the edge of the map it
        // is about to cross, or at the stop where it rejoins its route after a detour along a street with no lamps.
        float sc = STREET_LAMPS[v.nextLamp].col, sr = STREET_LAMPS[v.nextLamp].row, last = FIRST_ROW + NUM_ROWS - 1;
        int edge = -1;
        if (v.pos.c >= -0.5f && v.pos.c <= 13.5f && v.pos.r >= FIRST_ROW - 0.5f && v.pos.r <= last + 0.5f) edge = v.nextLamp;
        else if (v.pos.c < -0.5f && sc <= 1) edge = lampExactly(0, sr);
        else if (v.pos.c > 13.5f && sc >= 12) edge = lampExactly(13, sr);
        else if (v.pos.r < FIRST_ROW - 0.5f && sr <= FIRST_ROW + 1) edge = lampExactly(sc, FIRST_ROW);
        else if (v.pos.r > last + 0.5f && sr >= last - 1) edge = lampExactly(sc, last);
        s.lead = edge >= 0 && onRoute(slot, edge) ? edge : -1;
      }
      s.slot = slot; s.lastMs = nowMs;
    }
    for (auto it = seen_.begin(); it != seen_.end();)
      it = (it->second.slot == slot && it->second.lastMs != nowMs) || nowMs - it->second.lastMs > 180000u
               ? seen_.erase(it) : std::next(it);
  }

  bool twoWayOnly = false;       // show the lamp ahead of a bus on the map only where its route runs both ways on one street
  void clear() { seen_.clear(); }
  size_t count() const { return seen_.size(); }
  size_t onBoard() const { size_t n = 0; for (const auto& kv : seen_) if (kv.second.lamp >= 0) n++; return n; }

  // Colour for every street lamp. Two buses on one lamp take turns, one second each.
  // The dim lamp is the corner behind each bus, or with ahead = true the corner it is heading for.
  // With ownBlinkMs above zero the dim lamp blinks on and off for that long, each bus on its own beat, so the
  // lamps twinkle rather than blink together.
  void render(const Color* slotColor, uint8_t busLevel, uint8_t tailLevel, uint32_t nowMs, Color* out, bool ahead = false,
              uint16_t ownBlinkMs = 0) const {
    uint8_t nBus[NUM_STREET] = {0}, pick[NUM_STREET];
    int8_t tail[NUM_STREET];
    bool dark[NUM_STREET] = {false};
    for (int i = 0; i < NUM_STREET; i++) { tail[i] = -1; pick[i] = 0; }
    uint32_t turn = nowMs / 1000;
    for (const auto& kv : seen_) {
      const Seen& s = kv.second;
      if (s.lamp >= 0) nBus[s.lamp]++;
      int16_t dim = ahead ? s.lead : s.tail;
      if (dim >= 0 && tail[dim] < 0) {
        tail[dim] = s.slot;
        if (ownBlinkMs) dark[dim] = ((nowMs + std::hash<std::string>()(kv.first) % (2u * ownBlinkMs)) / ownBlinkMs) % 2;
      }
    }
    uint8_t idx[NUM_STREET] = {0};
    for (const auto& kv : seen_) {
      const Seen& s = kv.second;
      if (s.lamp < 0) continue;
      if (idx[s.lamp]++ == turn % nBus[s.lamp]) pick[s.lamp] = s.slot;
    }
    for (int i = 0; i < NUM_STREET; i++) {
      if (nBus[i]) out[i] = scale(slotColor[pick[i]], busLevel);
      else if (tail[i] >= 0 && !dark[i]) out[i] = scale(slotColor[tail[i]], tailLevel);
      else out[i] = {0, 0, 0};
    }
  }

  int lampOf(const std::string& id) const { auto it = seen_.find(id); return it == seen_.end() ? -1 : it->second.lamp; }
  int tailOf(const std::string& id) const { auto it = seen_.find(id); return it == seen_.end() ? -1 : it->second.tail; }
  int leadOf(const std::string& id) const { auto it = seen_.find(id); return it == seen_.end() ? -1 : it->second.lead; }

 private:
  struct Seen { int16_t lamp = -1, tail = -1, lead = -1, from = -1; uint8_t slot = 0; uint32_t lastMs = 0; };
  std::map<std::string, Seen> seen_;

  static bool near(int a, int b) {
    float dc = STREET_LAMPS[a].col - STREET_LAMPS[b].col, dr = STREET_LAMPS[a].row - STREET_LAMPS[b].row;
    return dc * dc + dr * dr <= 1.6f * 1.6f;
  }
  static int lampAhead(int lamp, char dir) {
    switch (dir) {
      case 'N': return lampBehind(lamp, 'S');
      case 'S': return lampBehind(lamp, 'N');
      case 'E': return lampBehind(lamp, 'W');
      case 'W': return lampBehind(lamp, 'E');
      default: return -1;
    }
  }
  static int lampBehind(int lamp, char dir) {
    Pt p = {STREET_LAMPS[lamp].col, STREET_LAMPS[lamp].row};
    switch (dir) {
      case 'N': p.r += 1; break;
      case 'S': p.r -= 1; break;
      case 'E': p.c -= 1; break;
      case 'W': p.c += 1; break;
      default: return -1;
    }
    int b = snapToLamp(p);
    return b == lamp ? -1 : b;
  }
};

// ---------- detours ----------

// True if a detour's location text names a corner on the board, e.g. "7th & Washington Ave".
inline bool locationOnBoard(const char* text) {
  static const char* NS[] = {"BROAD", "13TH", "12TH", "11TH", "10TH", "9TH", "8TH", "7TH", "6TH", "5TH", "4TH", "3RD", "2ND", "FRONT", "MOYAMENSING", "WATER"};
  if (!text) return false;
  bool ns = false, ew = false, any = false; std::string tok, prev;
  auto flush = [&]() {
    if (tok.empty()) return;
    for (const char* n : NS) if (tok == n) ns = true;
    for (int i = 1; i < NUM_ROWS; i++) if (tok == ROW_FIT[i].name) ew = true;
    if (prev == "SOUTH" && (tok == "ST" || tok == "STREET")) ew = true;   // South St, not "South 10th St"
    if (tok == "PASSYUNK") any = true;
    prev = tok; tok.clear();
  };
  for (const char* p = text; ; p++) {
    char ch = *p;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) tok += ch;
    else {
      if (tok == "LANE" || tok == "LN") return false;   // Washington Lane is a different street
      flush();
      if (!*p) break;
    }
  }
  return (ns && ew) || (any && (ns || ew));
}

// The lamp at a named corner, e.g. "Morris St & 5th St", or -1 if it is not a corner with a lamp.
inline int cornerToLamp(const char* text) {
  static const char* NS[] = {"BROAD", "13TH", "12TH", "11TH", "10TH", "9TH", "8TH", "7TH", "6TH", "5TH", "4TH", "3RD", "2ND", "FRONT"};
  if (!text) return -1;
  float col = NAN, row = NAN; std::string tok, prev;
  auto flush = [&]() {
    if (tok.empty()) return;
    for (int i = 0; i < 14; i++) if (tok == NS[i]) col = float(i);
    if (tok == "MOYAMENSING") col = 10.5f;
    if (tok == "WATER") col = 13.0f;
    for (int i = 1; i < NUM_ROWS; i++) if (tok == ROW_FIT[i].name) row = float(FIRST_ROW + i);
    if (prev == "SOUTH" && (tok == "ST" || tok == "STREET")) row = float(FIRST_ROW);
    prev = tok; tok.clear();
  };
  for (const char* p = text; ; p++) {
    char ch = *p;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) tok += ch;
    else { flush(); if (!*p) break; }
  }
  if (std::isnan(col) || std::isnan(row)) return -1;
  for (int i = 0; i < NUM_STREET; i++)
    if (std::fabs(STREET_LAMPS[i].col - col) < 0.3f && STREET_LAMPS[i].row == row) return i;
  return -1;
}

// True if the notice is only about a closed stop, not a change of streets.
inline bool isStopNotice(const char* message) {
  if (!message) return false;
  std::string m;
  for (const char* p = message; *p; p++) m += (*p >= 'A' && *p <= 'Z') ? char(*p + 32) : *p;
  return m.find("discontinu") != std::string::npos && m.find(" via ") == std::string::npos;
}

// Compass heading in degrees -> the street direction it is nearest. The grid is turned about 10 degrees clockwise.
inline char headingLetter(float degrees) {
  if (!(degrees >= 0 && degrees <= 360)) return 0;
  int q = int(std::fmod(degrees - 10.0f + 45.0f + 360.0f, 360.0f) / 90.0f);
  return "NESW"[q & 3];
}

inline char dirLetter(const char* s) {     // "NorthBound" -> 'N'
  if (!s || !*s) return 0;
  char c = *s; if (c >= 'a' && c <= 'z') c -= 32;
  return (c == 'N' || c == 'S' || c == 'E' || c == 'W') ? c : 0;
}

}  // namespace board
