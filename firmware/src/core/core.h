// Board logic with no hardware dependencies, so it can be tested on a computer.
//
//   bus position (lon/lat)  ->  street grid position  ->  nearest lamp
//   tracker: which lamp each bus is at, and the dim "tail" lamp it just left
//   detours: whether a SEPTA detour notice is about streets on the board
#pragma once
#include <cmath>
#include <cstdint>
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

// Stretches where a route's buses run both ways along the same street, so a bus lamp alone does not say which way it is going.
// Everywhere else the route is a one-way pair (7th/8th, 11th/12th, Tasker/Morris ...) and the street itself gives the direction.
struct TwoWay { const char* route; float c0, r0, c1, r1; };
constexpr TwoWay TWO_WAY[] = {
  {"4", 0, -6, 0, 17},
  {"7", 13, 4, 13, 11}, {"7", 0, 17, 13, 17},
  {"47", 7, 17, 9, 17},
  {"57", 11.5f, 0, 11, 3}, {"57", 11, 3, 11, 5}, {"57", 11, 5, 10.5f, 6}, {"57", 10.5f, 6, 10.5f, 9}, {"57", 10.5f, 9, 10, 10},
  {"63", 0, 17, 13, 17},
  {"64", 0, 0, 13, 0}, {"64", 13, 0, 13, 4},
  {"79", 0, 11, 13, 11},
};
inline bool twoWayAt(uint8_t slot, int lamp) {
  if (slot >= NUM_SLOTS || lamp < 0) return false;
  float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
  for (const TwoWay& w : TWO_WAY) {
    if (std::string(w.route) != SLOT_ROUTE[slot]) continue;
    float vc = w.c1 - w.c0, vr = w.r1 - w.r0, t = ((c - w.c0) * vc + (r - w.r0) * vr) / (vc * vc + vr * vr);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float dc = c - (w.c0 + t * vc), dr = r - (w.r0 + t * vr);
    if (dc * dc + dr * dr < 0.3f * 0.3f) return true;
  }
  return false;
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
        if (s.lamp >= 0 && lamp >= 0 && near(s.lamp, lamp)) s.tail = s.lamp;   // the corner it just left
        else s.tail = lamp >= 0 ? lampBehind(lamp, v.heading ? v.heading : v.dir) : -1;               // first sighting: infer from heading
        s.lamp = lamp;
      }
      // The lamp ahead: SEPTA's next stop when it is a corner on the board, otherwise one corner on in the way the bus points.
      char way = v.heading ? v.heading : v.dir;
      // A next stop more than a few blocks from the bus is not believed: on a detour SEPTA keeps naming the
      // regular stop the bus is skipping, which would leave a lone lamp lit far from any bus.
      bool nextOk = v.nextLamp >= 0 && v.nextLamp != lamp;
      if (nextOk) {
        float dc = STREET_LAMPS[v.nextLamp].col - v.pos.c, dr = STREET_LAMPS[v.nextLamp].row - v.pos.r;
        nextOk = dc * dc + dr * dr <= LEAD_REACH * LEAD_REACH;
      }
      if (nextOk && way) {                       // SEPTA sometimes still names a stop the bus has passed: it must not be behind the bus
        float dc = STREET_LAMPS[v.nextLamp].col - v.pos.c, dr = STREET_LAMPS[v.nextLamp].row - v.pos.r;
        float along = way == 'S' ? dr : way == 'N' ? -dr : way == 'E' ? dc : -dc;
        nextOk = along > -0.6f;
      }
      if (nextOk && lamp >= 0) {                 // a bus on the map: the stop must be further along its own street, or the next corner
        float dc = STREET_LAMPS[v.nextLamp].col - STREET_LAMPS[lamp].col, dr = STREET_LAMPS[v.nextLamp].row - STREET_LAMPS[lamp].row;
        nextOk = dc == 0 || dr == 0 || dc * dc + dr * dr <= 1.6f * 1.6f;
      }
      // A bus with no lamp of its own shows a lamp ahead only where it is about to appear: at the map edge it is
      // about to cross, or at the stop where it rejoins its route after a detour along a street with no lamps.
      bool entering = false;
      if (lamp < 0 && nextOk) {
        float sc = STREET_LAMPS[v.nextLamp].col, sr = STREET_LAMPS[v.nextLamp].row, last = FIRST_ROW + NUM_ROWS - 1;
        bool inside = v.pos.c >= -0.5f && v.pos.c <= 13.5f && v.pos.r >= FIRST_ROW - 0.5f && v.pos.r <= last + 0.5f;
        entering = inside ||                       // detoured onto a street with no lamps, about to rejoin its route
                   (v.pos.c < -0.5f && sc <= 1) || (v.pos.c > 13.5f && sc >= 12) ||
                   (v.pos.r < FIRST_ROW - 0.5f && sr <= FIRST_ROW + 1) || (v.pos.r > last + 0.5f && sr >= last - 1);
      }
      if (lamp >= 0) s.lead = twoWayOnly && !twoWayAt(slot, lamp) ? -1 : nextOk ? v.nextLamp : lampAhead(lamp, way);
      else s.lead = entering ? v.nextLamp : -1;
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
  void render(const Color* slotColor, uint8_t busLevel, uint8_t tailLevel, uint32_t nowMs, Color* out, bool ahead = false) const {
    uint8_t nBus[NUM_STREET] = {0}, pick[NUM_STREET];
    int8_t tail[NUM_STREET];
    for (int i = 0; i < NUM_STREET; i++) { tail[i] = -1; pick[i] = 0; }
    uint32_t turn = nowMs / 1000;
    for (const auto& kv : seen_) {
      const Seen& s = kv.second;
      if (s.lamp >= 0) nBus[s.lamp]++;
      int16_t dim = ahead ? s.lead : s.tail;
      if (dim >= 0 && tail[dim] < 0) tail[dim] = s.slot;
    }
    uint8_t idx[NUM_STREET] = {0};
    for (const auto& kv : seen_) {
      const Seen& s = kv.second;
      if (s.lamp < 0) continue;
      if (idx[s.lamp]++ == turn % nBus[s.lamp]) pick[s.lamp] = s.slot;
    }
    for (int i = 0; i < NUM_STREET; i++) {
      if (nBus[i]) out[i] = scale(slotColor[pick[i]], busLevel);
      else if (tail[i] >= 0) out[i] = scale(slotColor[tail[i]], tailLevel);
      else out[i] = {0, 0, 0};
    }
  }

  int lampOf(const std::string& id) const { auto it = seen_.find(id); return it == seen_.end() ? -1 : it->second.lamp; }
  int tailOf(const std::string& id) const { auto it = seen_.find(id); return it == seen_.end() ? -1 : it->second.tail; }
  int leadOf(const std::string& id) const { auto it = seen_.find(id); return it == seen_.end() ? -1 : it->second.lead; }

 private:
  struct Seen { int16_t lamp = -1, tail = -1, lead = -1; uint8_t slot = 0; uint32_t lastMs = 0; };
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
