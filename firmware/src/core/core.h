// Board logic with no hardware dependencies, so it can be tested on a computer.
//
//   bus position (lon/lat)  ->  street grid position  ->  nearest lamp
//   tracker: which lamp each bus is at, and the dim "tail" lamp it just left
//   countdown: minutes until the next bus reaches a home stop, from SEPTA's scheduled running times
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

struct Pt { float c, r; };             // street grid: column (Broad=0..Front=13), row (Washington=0..Snyder=11)
struct Color { uint8_t r, g, b; };

inline Color scale(Color x, uint8_t level) {   // level 0..255
  return {uint8_t(x.r * level / 255), uint8_t(x.g * level / 255), uint8_t(x.b * level / 255)};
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

// Stretch the strip between Washington and Ellsworth so Washington lands on row 0.
inline Pt rectify(Pt p) {
  const float ellsworth = 0.94f;
  if (p.r >= ellsworth) return p;
  float w = washingtonRow(p.c);
  if (p.r <= w) return {p.c, p.r - w};
  return {p.c, (p.r - w) / (ellsworth - w)};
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
  int best = -1; float bestD = SNAP_RADIUS * SNAP_RADIUS;
  for (int i = 0; i < NUM_STREET; i++) {
    float dc = p.c - STREET_LAMPS[i].col, dr = p.r - STREET_LAMPS[i].row;
    float d = dc * dc + dr * dr;
    if (d < bestD) { bestD = d; best = i; }
  }
  return best;
}

// ---------- tracker: lamps and tails ----------

struct Vehicle {
  std::string id;
  uint8_t slot;                  // route's key slot (index into the colour table)
  char dir;                      // 'N','S','E','W' or 0
  Pt pos;                        // grid position, after rectify and zones
  double lon = 0, lat = 0;       // reported position, used by the countdown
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
        else s.tail = lamp >= 0 ? lampBehind(lamp, v.dir) : -1;               // first sighting: infer from heading
        s.lamp = lamp;
      }
      s.slot = slot; s.lastMs = nowMs;
    }
    for (auto it = seen_.begin(); it != seen_.end();)
      it = (it->second.slot == slot && it->second.lastMs != nowMs) || nowMs - it->second.lastMs > 180000u
               ? seen_.erase(it) : std::next(it);
  }

  void clear() { seen_.clear(); }
  size_t count() const { return seen_.size(); }

  // Colour for every street lamp. Two buses on one lamp take turns, one second each.
  void render(const Color* slotColor, uint8_t busLevel, uint8_t tailLevel, uint32_t nowMs, Color* out) const {
    uint8_t nBus[NUM_STREET] = {0}, pick[NUM_STREET];
    int8_t tail[NUM_STREET];
    for (int i = 0; i < NUM_STREET; i++) { tail[i] = -1; pick[i] = 0; }
    uint32_t turn = nowMs / 1000;
    for (const auto& kv : seen_) {
      const Seen& s = kv.second;
      if (s.lamp >= 0) nBus[s.lamp]++;
      if (s.tail >= 0 && tail[s.tail] < 0) tail[s.tail] = s.slot;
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

 private:
  struct Seen { int16_t lamp = -1, tail = -1; uint8_t slot = 0; uint32_t lastMs = 0; };
  std::map<std::string, Seen> seen_;

  static bool near(int a, int b) {
    float dc = STREET_LAMPS[a].col - STREET_LAMPS[b].col, dr = STREET_LAMPS[a].row - STREET_LAMPS[b].row;
    return dc * dc + dr * dr <= 1.6f * 1.6f;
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

// ---------- countdown ----------

// A stop a bus passes on its way to the home stop, and SEPTA's scheduled minutes from there to the home stop.
struct TimedPt { double lon, lat; float minutes; };

// One stretch of the approach. The first leg is the route in the direction that serves the stop. A second
// leg, where there is one, is the opposite direction running to the terminus where the bus turns round; its
// minutes are a minimum, since the wait at the terminus is not known.
struct Leg { char dir; std::vector<TimedPt> pts; };   // pts ordered far to near

struct CountRow {
  std::string route;
  std::vector<Leg> legs;
};

// Minutes from a position to the home stop along one leg, or -1 if the position is not on it (within 200 m).
inline float minutesAlong(const Leg& leg, double lon, double lat) {
  if (leg.pts.size() < 2) return -1;
  const double kx = 111320.0 * std::cos(lat * 0.017453292519943295), ky = 110540.0;
  double best = 200.0 * 200.0; float minutes = -1;
  for (size_t i = 0; i + 1 < leg.pts.size(); i++) {
    const TimedPt& a = leg.pts[i]; const TimedPt& b = leg.pts[i + 1];
    double vx = (b.lon - a.lon) * kx, vy = (b.lat - a.lat) * ky;
    double px = (lon - a.lon) * kx, py = (lat - a.lat) * ky;
    double len2 = vx * vx + vy * vy;
    double raw = len2 > 0 ? (px * vx + py * vy) / len2 : 0;
    double t = raw < 0 ? 0 : raw > 1 ? 1 : raw;
    double dx = px - t * vx, dy = py - t * vy, d2 = dx * dx + dy * dy;
    if (d2 >= best) continue;
    best = d2;
    bool pastEnd = i + 2 == leg.pts.size() && (raw - 1) * std::sqrt(len2) > 40.0;   // more than 40 m beyond the last stop
    minutes = pastEnd ? -1 : a.minutes + float(t) * (b.minutes - a.minutes);
  }
  return minutes;
}

// Minutes until the next bus reaches the home stop, or -1 if no bus is on its way.
inline float minutesToStop(const CountRow& row, const std::vector<Vehicle>& buses) {
  float best = -1;
  for (const Vehicle& v : buses)
    for (const Leg& leg : row.legs) {
      if (leg.dir != v.dir) continue;
      float m = minutesAlong(leg, v.lon, v.lat);
      if (m >= 0 && (best < 0 || m < best)) best = m;
    }
  return best;
}

// Which countdown lamp to light: 0..7 for 20+, 20, 15, 10, 6, 4, 2, DUE; -1 for none.
inline int countdownStep(float minutes) {
  static const float limit[] = {20, 15, 10, 6, 4, 2, 1};   // lamp 1 means "20 or less", lamp 7 "1 or less"
  if (minutes < 0) return -1;
  int step = 0;
  for (int i = 0; i < 7; i++) if (minutes <= limit[i]) step = i + 1;
  return step;
}

// ---------- detours ----------

// True if a detour's location text names a corner on the board, e.g. "7th & Washington Ave".
inline bool locationOnBoard(const char* text) {
  static const char* NS[] = {"BROAD", "13TH", "12TH", "11TH", "10TH", "9TH", "8TH", "7TH", "6TH", "5TH", "4TH", "3RD", "2ND", "FRONT", "MOYAMENSING", "WATER"};
  static const char* EW[] = {"WASHINGTON", "ELLSWORTH", "FEDERAL", "WHARTON", "REED", "DICKINSON", "TASKER", "MORRIS", "MOORE", "MIFFLIN", "MCKEAN", "SNYDER"};
  if (!text) return false;
  bool ns = false, ew = false, any = false; std::string tok;
  auto flush = [&]() {
    if (tok.empty()) return;
    for (const char* n : NS) if (tok == n) ns = true;
    for (const char* n : EW) if (tok == n) ew = true;
    if (tok == "PASSYUNK") any = true;
    tok.clear();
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

// True if the notice is only about a closed stop, not a change of streets.
inline bool isStopNotice(const char* message) {
  if (!message) return false;
  std::string m;
  for (const char* p = message; *p; p++) m += (*p >= 'A' && *p <= 'Z') ? char(*p + 32) : *p;
  return m.find("discontinu") != std::string::npos && m.find(" via ") == std::string::npos;
}

inline char dirLetter(const char* s) {     // "NorthBound" -> 'N'
  if (!s || !*s) return 0;
  char c = *s; if (c >= 'a' && c <= 'z') c -= 32;
  return (c == 'N' || c == 'S' || c == 'E' || c == 'W') ? c : 0;
}

}  // namespace board
