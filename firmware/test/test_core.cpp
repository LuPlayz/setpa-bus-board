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
  {"64", 0,   -1.0f, 13.4f, -0.6f, 1.5f, NAN, 0.0f},      // 64 runs on Washington, never Ellsworth
  {"57", 'S',  9.5f, 11.8f, -0.45f, 1.3f, NAN, 0.0f},     // 57 south turns onto Washington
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
    // north of Washington
    {"South St & 10th St",          39.942751, -75.158722, "40", 'E',  4,   -6},
    {"South St & 4th St",           39.941570, -75.149293, "40", 'E', 10,   -6},
    {"12th St & Bainbridge St",     39.942419, -75.162030, "45", 'S',  2,   -5},
    {"4th St & Bainbridge St",      39.940892, -75.149425, "57", 'S', 10,   -5},
    {"11th St & Fitzwater St",      39.941086, -75.160570, "45", 'N',  3,   -4},
    {"8th St & Christian St",       39.938667, -75.156376, "47", 'S',  6,   -2},
    {"3rd St & Christian St",       39.936419, -75.148616, "57", 'N', 11,   -2},
    {"Broad St & Carpenter St",     39.938858, -75.166435, "4",  'N',  0,   -1},
    // south of Snyder
    {"11th St & Jackson St",        39.922362, -75.164678, "45", 'N',  3,   12},
    {"4th St & Wolf St",            39.919902, -75.154063, "57", 'S', 10,   13},
    {"7th St & Wolf St",            39.920359, -75.158665, "47", 'N',  7,   13},
    {"Broad St & Ritner St",        39.920794, -75.170597, "4",  'S',  0,   14},
    {"8th St & Porter St",          39.918230, -75.160869, "47", 'S',  6,   15},
    {"2nd St & Porter St",          39.916807, -75.150924, "57", 'N', 12,   15},
    {"12th St & Shunk St",          39.917771, -75.167457, "45", 'S',  2,   16},
    {"Broad St & Oregon Av",        39.916387, -75.171274, "4",  'S',  0,   17},
    {"Oregon Av & 5th St",          39.915035, -75.156573, "63", 'E',  9,   17},
    {"Snyder Av & 2nd St",          39.921795, -75.150090, "57", 'N', 12,   11},
  };
  for (const Case& k : cases) {
    Pt p = busToGrid(k.lon, k.lat, k.route, k.dir, ZONES);
    int got = snapToLamp(p), want = lampAt(k.col, k.row);
    CHECK(got == want && want >= 0, "%s (route %s): grid %.2f,%.2f -> lamp %.1f,%.1f, wanted %.1f,%.1f", k.stop, k.route, p.c, p.r,
          got >= 0 ? STREET_LAMPS[got].col : -9, got >= 0 ? STREET_LAMPS[got].row : -9, k.col, k.row);
  }

  // Far outside the map: no lamp.
  CHECK(snapToLamp(busToGrid(-75.1652, 39.9526, "4", 'N', ZONES)) == -1, "City Hall should be off the board");
  CHECK(snapToLamp(busToGrid(-75.171990, 39.914354, "4", 'S', ZONES)) == -1, "Broad & Bigler, south of Oregon, should be off the board");
  CHECK(snapToLamp(busToGrid(-75.165210, 39.944514, "4", 'N', ZONES)) == -1, "Broad & Lombard, north of South St, should be off the board");
  CHECK(snapToLamp(busToGrid(-75.158258, 39.943821, "40", 'W', ZONES)) == -1, "route 40 westbound on Lombard should be off the board");
  CHECK(snapToLamp(busToGrid(-75.150421, 39.942858, "40", 'W', ZONES)) == -1, "Lombard & 5th should be off the board");
  CHECK(snapToLamp(busToGrid(-75.145074, 39.927513, "7", 'N', ZONES)) == -1, "Columbus Blvd should be off the board");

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

  // Detours: only ones that name a corner on the board, and not plain stop closures.
  {
    CHECK(locationOnBoard("7th & Washington Ave"), "7th & Washington is on the board");
    CHECK(locationOnBoard("8th & Dickinson "), "8th & Dickinson is on the board");
    CHECK(locationOnBoard("Moyamensing Av & Morris St"), "Moyamensing & Morris is on the board");
    CHECK(locationOnBoard("FRONT ST & SNYDER AV"), "capitals are fine");
    CHECK(!locationOnBoard("10th St & Duncannon Ave"), "one board street is not enough");
    CHECK(locationOnBoard("South St & 4th St") && locationOnBoard("Broad & Oregon Av") && locationOnBoard("8th St & Christian"), "the new rows count");
    CHECK(!locationOnBoard("South 10th St & Duncannon Ave"), "South as a direction is not South St");
    CHECK(!locationOnBoard("29th & Reed"), "29th is not 9th");
    CHECK(!locationOnBoard("Graysferry &  Washington"), "Grays Ferry & Washington is west of the board");
    CHECK(!locationOnBoard("Broad St & Washington Ln"), "Washington Lane is a different street");
    CHECK(!locationOnBoard("") && !locationOnBoard(nullptr), "empty text");
    CHECK(isStopNotice("Discontinued Transit Stop  EB at 2nd & Washington   until 12-31-2026"), "a closed stop is not a detour");
    CHECK(!isStopNotice("24/7 until 12-03-2026 NB via 7th Street R - Washington L  - 3rd L  - Lombard R - 7th"), "a reroute is a detour");
  }

  CHECK(headingLetter(8.5f) == 'N' && headingLetter(99) == 'E' && headingLetter(192) == 'S' && headingLetter(279) == 'W' && headingLetter(355) == 'N', "headings");
  {
    Tracker t; Vehicle v{"b", 7, 'S', {5, 17}}; v.heading = 'W';      // route 63: labelled southbound, driving west on Oregon
    t.update(7, {v}, 1000);
    CHECK(t.tailOf("b") == lampAt(6, 17), "tail goes by the way the bus is pointing");
  }
  // The lamp ahead: SEPTA's next stop where it names a corner on the board, otherwise by heading.
  {
    CHECK(cornerToLamp("Morris St & 5th St") == lampAt(9, 7), "Morris & 5th");
    CHECK(cornerToLamp("7th St & Wolf St") == lampAt(7, 13), "7th & Wolf");
    CHECK(cornerToLamp("South St & 10th St") == lampAt(4, -6), "South St & 10th");
    CHECK(cornerToLamp("Oregon Av & Broad St - FS") == lampAt(0, 17), "Oregon & Broad, far side");
    CHECK(cornerToLamp("Moyamensing Av & Morris St") == lampAt(10.5f, 7), "Moyamensing & Morris");
    CHECK(cornerToLamp("Broad St & Girard Av") == -1 && cornerToLamp("") == -1 && cornerToLamp(nullptr) == -1, "corners off the board");
    Tracker t; Color colors[NUM_SLOTS] = {}; colors[2] = {255, 0, 0}; Color out[NUM_STREET];
    Vehicle a{"a", 2, 'E', {7, 7}}; a.nextLamp = cornerToLamp("Morris St & 6th St");
    t.update(2, {a}, 1000);
    CHECK(t.leadOf("a") == lampAt(8, 7), "lead lamp is the next stop");
    t.render(colors, 255, 30, 1000, out, true);
    CHECK(out[lampAt(7, 7)].r == 255 && out[lampAt(8, 7)].r == 30 && out[lampAt(6, 7)].r == 0, "dim lamp ahead, none behind");
    t.render(colors, 255, 30, 1000, out, false);
    CHECK(out[lampAt(6, 7)].r == 30 && out[lampAt(8, 7)].r == 0, "dim lamp behind when asked");
    int lit = 0, busLit = 0;                              // own-beat blink: on half the time, bus lamp never blinks
    for (uint32_t ms = 5000; ms < 7000; ms += 100) {
      t.render(colors, 255, 30, ms, out, true, 1000);
      lit += out[lampAt(8, 7)].r == 30; busLit += out[lampAt(7, 7)].r == 255;
    }
    CHECK(lit == 10 && busLit == 20, "own-beat blink is on half the time (%d of 20), bus steady (%d)", lit, busLit);
    Vehicle b{"b", 2, 'E', {8, 7}};                        // no next stop given: one corner on, by direction
    t.update(2, {b}, 2000);
    CHECK(t.leadOf("b") == lampAt(9, 7), "lead lamp by heading");
    Vehicle c{"c", 2, 'E', {-3, 7}}; c.nextLamp = cornerToLamp("Morris St & Broad St");   // still west of the map
    t.update(2, {c}, 3000);
    CHECK(t.lampOf("c") == -1 && t.leadOf("c") == lampAt(0, 7), "a bus about to enter shows its lamp ahead at the edge");
    Vehicle c2{"c2", 2, 'E', {5.5f, 8.5f}}; c2.nextLamp = cornerToLamp("Morris St & 5th St");   // inside the map but on no lamp street
    Tracker t2; t2.update(2, {c2}, 3000);
    if (t2.lampOf("c2") == -1) CHECK(t2.leadOf("c2") == cornerToLamp("Morris St & 5th St"), "a detoured bus about to rejoin its route shows the lamp ahead");
    Vehicle c3{"c3", 2, 'E', {-2, 7}}; c3.nextLamp = cornerToLamp("Morris St & 11th St");     // outside, but the stop is not at the edge
    t2.update(2, {c3}, 3500);
    CHECK(t2.leadOf("c3") == -1, "a bus outside the map only lights a lamp at the edge");
    CHECK(t.onBoard() == 0 && t.count() == 1, "on-map count");
    Vehicle e{"e", 2, 'E', {-9, 2}}; e.nextLamp = cornerToLamp("Morris St & Broad St");    // detoured, far from the stop SEPTA names
    t.update(2, {e}, 4000);
    CHECK(t.lampOf("e") == -1 && t.leadOf("e") == -1, "a far-off bus lights nothing");
    Vehicle f{"f", 2, 'E', {2, 7}}; f.nextLamp = cornerToLamp("Morris St & 3rd St");       // on the map, but the named stop is 9 blocks on
    t.update(2, {f}, 5000);
    CHECK(t.leadOf("f") == lampAt(3, 7), "an unbelievable next stop falls back to one corner ahead");
    Vehicle p{"p", 5, 'S', {6, 0}}; p.heading = 'S'; p.nextLamp = cornerToLamp("8th St & Catharine St");   // SEPTA names a stop the bus already passed
    Tracker t3; t3.update(5, {p}, 1000);
    CHECK(cornerToLamp("8th St & Catharine St") >= 0 && t3.lampOf("p") >= 0 && t3.leadOf("p") == cornerToLamp("8th St & Ellsworth St"), "a stop behind the bus is not believed");
    { Tracker w; w.twoWayOnly = true;
      Vehicle a{"a", 5, 'S', {6, 3}}, b{"b", 0, 'S', {0, 3}}, c{"c", 6, 'N', {10.5f, 7}}, d{"d", 6, 'S', {10, -3}}, e{"e", 8, 'W', {5, 0}};
      w.update(5, {a}, 1000); w.update(0, {b}, 1000); w.update(6, {c, d}, 1000); w.update(8, {e}, 1000);
      CHECK(w.lampOf("a") >= 0 && w.leadOf("a") == -1, "47 on 8th St is one-way: solid lamp only");
      CHECK(w.leadOf("b") == lampAt(0, 4), "4 on Broad St runs both ways: lamp ahead shown");
      CHECK(w.leadOf("c") == lampAt(10.5f, 6), "57 on Moyamensing runs both ways: lamp ahead shown");
      CHECK(w.lampOf("d") >= 0 && w.leadOf("d") == -1, "57 on 3rd St is one-way: solid lamp only");
      CHECK(w.leadOf("e") == lampAt(4, 0), "64 on Washington runs both ways: lamp ahead shown");
    }
    { Tracker w;                                   // the lamp ahead stays on the bus's own route, one corner on
      Vehicle a{"a", 6, 'S', {10, 11}}; a.heading = 'E';                                          // 57 crossing Snyder, pointing along it
      Vehicle b{"b", 4, 'S', {2, 3}}; b.heading = 'S'; b.nextLamp = cornerToLamp("12th St & Dickinson St");   // 45, stop two corners on
      Vehicle c{"c", 4, 'S', {2, -8}}; c.heading = 'S'; c.nextLamp = cornerToLamp("12th St & Bainbridge St"); // 45 still north of South St
      w.update(6, {a}, 1000); w.update(4, {b, c}, 1000);
      CHECK(w.leadOf("a") == -1 || onRoute(6, w.leadOf("a")), "57 never blinks a lamp on the 79's street");
      CHECK(w.leadOf("a") != lampAt(11, 11) || onRoute(6, lampAt(11, 11)), "57 at Snyder stays on its own line");
      CHECK(w.leadOf("b") == lampAt(2, 4), "a stop two corners on still blinks the very next corner");
      CHECK(w.lampOf("c") == -1 && w.leadOf("c") == lampAt(2, -6), "a bus about to enter blinks the lamp on the edge itself");
    }
    { Tracker w;                                   // every bus on its line gets a lamp ahead, whatever SEPTA leaves out
      Vehicle a{"a", 2, 'W', {5, 6}};                                   // 29 on Tasker: no next stop, no heading
      Vehicle b{"b", 2, 'E', {13, 7}}; b.heading = 'E';                 // 29 at Front & Morris, about to turn north
      Vehicle c{"c", 4, 'N', {3, 6}}; c.heading = 'N';                  // 45 at 11th & Tasker, where it bears off along Passyunk
      Vehicle d{"d", 5, 0, {6, 3}};                                     // 47 on 8th St with nothing known at all: the street is one-way south
      Vehicle e{"e", 6, 'N', {11, 1}};                                  // 57 on 3rd St above Washington
      w.update(2, {a, b}, 1000); w.update(4, {c}, 1000); w.update(5, {d}, 1000); w.update(6, {e}, 1000);
      CHECK(w.leadOf("a") == lampAt(4, 6), "29 on Tasker blinks the next corner west");
      CHECK(w.leadOf("b") == lampAt(13, 6), "29 at Front St follows its turn");
      CHECK(w.leadOf("c") == lampAt(4, 4), "45 follows Passyunk to 10th & Reed");
      CHECK(w.leadOf("d") == lampAt(6, 4), "a one-way street gives the direction when SEPTA gives none");
      CHECK(w.leadOf("e") == lampAt(11, 0), "57 northbound above Washington");
    }
    Vehicle g{"g", 2, 'E', {7, 9}}; g.nextLamp = cornerToLamp("Morris St & 5th St");     // detoured onto another street, two blocks from its stop
    t.update(2, {g}, 6000);
    CHECK(t.lampOf("g") == lampAt(7, 9) && t.leadOf("g") != lampAt(9, 7), "a detoured bus does not light a lamp back on its regular street");
    Vehicle h{"h", 2, 'N', {10.4f, 9.0f}}; h.nextLamp = cornerToLamp("Morris St & Moyamensing Av");   // a real case: route 29 running up Moyamensing
    t.update(2, {h}, 7000);
    CHECK(t.lampOf("h") == lampAt(10.5f, 9) && t.leadOf("h") == lampAt(10.5f, 8), "a detoured bus on another street blinks one corner on");
  }

  CHECK(dirLetter("NorthBound") == 'N' && dirLetter("westbound") == 'W' && dirLetter("") == 0 && dirLetter(nullptr) == 0, "direction letters");

  {  // From a recording of live buses: SEPTA's next stop lagging a corner behind the bus must not put the blink behind it.
    int slot40 = 0, slot47 = 0;
    for (int k = 0; k < NUM_SLOTS; k++) { if (std::string(SLOT_ROUTE[k]) == "40") slot40 = k; if (std::string(SLOT_ROUTE[k]) == "47") slot47 = k; }
    Tracker t; Vehicle v{"x", (uint8_t)slot40, 'E', {9.53f, -6.07f}}; v.heading = 'E'; v.nextLamp = cornerToLamp("South St & 5th St");
    t.update(slot40, {v}, 1000);
    CHECK(t.lampOf("x") == lampAt(10, -6) && t.leadOf("x") == lampAt(11, -6), "40 eastbound past 5th: blink is 3rd, not 5th behind it");
    Tracker u; Vehicle w{"y", (uint8_t)slot47, 'S', {6.0f, 16.96f}}; w.heading = 'S';     // heading is stale too: it is driving east on Oregon
    u.update(slot47, {w}, 1000);
    w.pos = {6.84f, 16.96f}; w.nextLamp = cornerToLamp("8th St & Oregon Av"); u.update(slot47, {w}, 2000);
    CHECK(u.lampOf("y") == lampAt(7, 17) && u.leadOf("y") == lampAt(8, 17), "47 moving east on Oregon: blink is 6th, not 8th where it came from");
    w.pos = {7.79f, 16.96f}; w.nextLamp = cornerToLamp("Oregon Av & 7th St - FS"); u.update(slot47, {w}, 3000);
    w.pos = {8.82f, 16.99f}; u.update(slot47, {w}, 4000);
    CHECK(u.lampOf("y") == lampAt(9, 17) && u.leadOf("y") == lampAt(8, 17), "47 at the end of its line on Oregon: blink turns back to 6th");
  }
  std::printf(failures ? "\n%d check(s) failed\n" : "all checks passed\n", failures);
  return failures ? 1 : 0;
}
