// Tests for the board logic. Build and run on a computer, no board needed:
//   g++ -std=c++17 -I firmware/src/core firmware/test/test_core.cpp -o /tmp/test_core && /tmp/test_core
#include <cstdio>
#include <cstdlib>
#include "core.h"
using namespace board;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static int lampAt(float col, float row) {
  for (int i = 0; i < NUM_STREET; i++)
    if (STREET_LAMPS[i].col == col && STREET_LAMPS[i].row == row) return i;
  return -1;
}

static const std::vector<Zone> ZONES = {
  {"64", 0,   -1.0f, 13.4f, -1.0f, 1.5f, NAN, 0.0f},      // 64 runs on Washington, never Ellsworth
  {"57", 'S',  9.5f, 11.8f, -1.0f, 1.3f, NAN, 0.0f},      // 57 south turns onto Washington
  {"57", 0,   10.2f, 11.2f,  5.5f, 9.5f, 10.5f, NAN},     // 57 on Moyamensing, between 4th and 3rd
};

struct Case { const char* stop; double lat, lon; const char* route; char dir; float col, row; };

int main() {
  // Real SEPTA stop coordinates (GTFS feed v202611220) and the lamp each should light.
  const Case cases[] = {
    {"Morris St & 5th St",          39.927301, -75.154094, "29", 'E',  9,    7},
    {"Tasker St & 5th St",          39.928603, -75.153581, "29", 'W',  9,    6},
    {"7th St & Morris St",          39.927691, -75.157056, "47", 'N',  7,    7},
    {"8th St & Morris St",          39.928061, -75.158730, "47", 'S',  6,    7},
    {"Moyamensing Av & Morris St",  39.926884, -75.151133, "57", 'N', 10.5f, 7},
    {"Moyamensing Av & Tasker St",  39.928088, -75.150668, "57", 'S', 10.5f, 6},
    {"Moyamensing Av & Mifflin St", 39.924503, -75.152039, "57", 'N', 10.5f, 9},
    {"Washington Av & Broad St",    39.937922, -75.166580, "64", 'E',  0,    0},
    {"Washington Av & 8th St",      39.935902, -75.157001, "64", 'E',  6,    0},
    {"Washington Av & 3rd St",      39.934029, -75.149440, "64", 'E', 11,    0},
    {"Washington Av & Front St",    39.933610, -75.145841, "64", 'E', 13,    0},
    {"3rd St & Ellsworth St",       39.933680, -75.149229, "57", 'N', 11,    1},
    {"12th St & Ellsworth St",      39.936192, -75.163399, "45", 'S',  2,    1},
    {"Broad St & Ellsworth St",     39.936861, -75.167080, "4",  'S',  0,    1},
    {"Snyder Av & Broad St",        39.924406, -75.169463, "79", 'W',  0,   11},
    {"Front St & Snyder Av",        39.921746, -75.148426, "7",  'N', 13,   11},
    {"Water St & Morris St",        39.926311, -75.146307, "7",  'S', 13,    7},
    {"Passyunk Av & 10th St",       39.931609, -75.161220, "45", 'N',  4,    4},
  };
  for (const Case& k : cases) {
    Pt p = busToGrid(k.lon, k.lat, k.route, k.dir, ZONES);
    int got = snapToLamp(p), want = lampAt(k.col, k.row);
    CHECK(got == want && want >= 0, "%s (route %s): grid %.2f,%.2f -> lamp %.1f,%.1f, wanted %.1f,%.1f", k.stop, k.route, p.c, p.r,
          got >= 0 ? STREET_LAMPS[got].col : -9, got >= 0 ? STREET_LAMPS[got].row : -9, k.col, k.row);
  }

  // Far outside the map: no lamp.
  CHECK(snapToLamp(busToGrid(-75.1652, 39.9526, "4", 'N', ZONES)) == -1, "City Hall should be off the board");
  CHECK(snapToLamp(busToGrid(-75.1700, 39.9120, "4", 'S', ZONES)) == -1, "south of Snyder should be off the board");

  // Tail lamp: the corner the bus just left; inferred from heading on first sight.
  {
    Tracker t;
    t.update(2, {{"bus1", 2, 'E', {7, 7}}}, 1000);
    CHECK(t.lampOf("bus1") == lampAt(7, 7), "bus at 7th & Morris");
    CHECK(t.tailOf("bus1") == lampAt(6, 7), "eastbound: first tail is one corner west");
    t.update(2, {{"bus1", 2, 'E', {8.1f, 7}}}, 2000);
    CHECK(t.lampOf("bus1") == lampAt(8, 7) && t.tailOf("bus1") == lampAt(7, 7), "tail follows the bus");
    t.update(2, {{"bus1", 2, 'E', {8.3f, 7}}}, 3000);
    CHECK(t.tailOf("bus1") == lampAt(7, 7), "tail stays while the bus is at the same corner");

    Color colors[NUM_SLOTS] = {}; colors[2] = {255, 0, 0}; colors[5] = {0, 0, 255};
    Color out[NUM_STREET];
    t.render(colors, 255, 30, 3000, out);
    CHECK(out[lampAt(8, 7)].r == 255, "bus lamp at full level");
    CHECK(out[lampAt(7, 7)].r == 30, "tail lamp dim");
    CHECK(out[lampAt(9, 7)].r == 0 && out[lampAt(9, 7)].b == 0, "other lamps dark");

    // Two buses on one corner take turns.
    t.update(5, {{"bus2", 5, 'S', {8, 7}}}, 4000);
    t.render(colors, 255, 30, 4000, out); bool redA = out[lampAt(8, 7)].r == 255;
    t.render(colors, 255, 30, 5000, out); bool redB = out[lampAt(8, 7)].r == 255;
    CHECK(redA != redB, "shared corner alternates between the two routes");

    // A bus missing from its route's next update disappears; other routes are untouched.
    t.update(2, {}, 6000);
    CHECK(t.lampOf("bus1") == -1 && t.lampOf("bus2") == lampAt(8, 7), "only the updated route is replaced");
    t.update(5, {{"bus2", 5, 'S', {8, 7}}}, 400000);
    CHECK(t.count() == 1, "bus2 still tracked");
  }

  // Countdown: minutes come from scheduled times at the stops along the approach.
  {
    // Morris St eastbound, three real stops: 7th, 6th, 5th (home).
    Leg east = {'E', {{-75.15722, 39.92771, 0.8f}, {-75.15566, 39.92751, 0.4f}, {-75.15409, 39.92730, 0.0f}}};
    // A made-up outbound leg on Tasker heading west, worth at least 4 more minutes.
    Leg west = {'W', {{-75.15358, 39.92860, 4.0f}, {-75.15202, 39.92841, 4.5f}, {-75.15057, 39.92821, 5.0f}}};
    CountRow row = {"29", {east, west}};
    auto bus = [](const char* id, char dir, double lon, double lat) { Vehicle v; v.id = id; v.slot = 2; v.dir = dir; v.pos = {0, 0}; v.lon = lon; v.lat = lat; return v; };

    float m = minutesToStop(row, {bus("a", 'E', -75.15644, 39.92761)});
    CHECK(std::fabs(m - 0.6f) < 0.05f, "halfway between 7th and 6th is about 0.6 min, got %.2f", m);
    CHECK(minutesToStop(row, {bus("b", 'E', -75.1700, 39.9500)}) < 0, "a bus nowhere near the approach does not count");
    CHECK(minutesToStop(row, {bus("c", 'W', -75.15644, 39.92761)}) < 0, "a westbound bus on Morris is not on the eastbound leg");
    m = minutesToStop(row, {bus("d", 'W', -75.15202, 39.92841)});
    CHECK(std::fabs(m - 4.5f) < 0.05f, "outbound bus counts with its minimum time, got %.2f", m);
    m = minutesToStop(row, {bus("d", 'W', -75.15202, 39.92841), bus("a", 'E', -75.15566, 39.92751)});
    CHECK(std::fabs(m - 0.4f) < 0.05f, "nearest bus wins, got %.2f", m);

    CHECK(minutesToStop(row, {bus("e", 'E', -75.15250, 39.92710)}) < 0, "a bus a block past the stop does not count");
    m = minutesToStop(row, {bus("f", 'E', -75.15395, 39.92728)});
    CHECK(m >= 0 && m < 0.1f, "a bus pulling away from the stop is still DUE, got %.2f", m);

    CHECK(countdownStep(-1) == -1, "no bus on its way: no lamp");
    CHECK(countdownStep(44) == 0 && countdownStep(20.5f) == 0, "more than 20: the 20+ lamp");
    CHECK(countdownStep(20) == 1 && countdownStep(16) == 1 && countdownStep(15) == 2, "20 / 15");
    CHECK(countdownStep(10) == 3 && countdownStep(7) == 3 && countdownStep(6) == 4, "10 / 6");
    CHECK(countdownStep(4) == 5 && countdownStep(2) == 6 && countdownStep(1) == 7 && countdownStep(0) == 7, "4 / 2 / DUE");
  }

  // Detours: only ones that name a corner on the board, and not plain stop closures.
  {
    CHECK(locationOnBoard("7th & Washington Ave"), "7th & Washington is on the board");
    CHECK(locationOnBoard("8th & Dickinson "), "8th & Dickinson is on the board");
    CHECK(locationOnBoard("Moyamensing Av & Morris St"), "Moyamensing & Morris is on the board");
    CHECK(locationOnBoard("FRONT ST & SNYDER AV"), "capitals are fine");
    CHECK(!locationOnBoard("10th St & Duncannon Ave"), "one board street is not enough");
    CHECK(!locationOnBoard("29th & Reed"), "29th is not 9th");
    CHECK(!locationOnBoard("Graysferry &  Washington"), "Grays Ferry & Washington is west of the board");
    CHECK(!locationOnBoard("Broad St & Washington Ln"), "Washington Lane is a different street");
    CHECK(!locationOnBoard("") && !locationOnBoard(nullptr), "empty text");
    CHECK(isStopNotice("Discontinued Transit Stop  EB at 2nd & Washington   until 12-31-2026"), "a closed stop is not a detour");
    CHECK(!isStopNotice("24/7 until 12-03-2026 NB via 7th Street R - Washington L  - 3rd L  - Lombard R - 7th"), "a reroute is a detour");
  }

  CHECK(dirLetter("NorthBound") == 'N' && dirLetter("westbound") == 'W' && dirLetter("") == 0 && dirLetter(nullptr) == 0, "direction letters");

  std::printf(failures ? "\n%d check(s) failed\n" : "all checks passed\n", failures);
  return failures ? 1 : 0;
}
