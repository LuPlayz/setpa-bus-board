// Helper for tools/live_check.py: runs live SEPTA data through the board logic and prints what the board would show.
// stdin:   "BUS route dir lon lat next_stop" and "DET route start end message" lines, tab-separated
#include <cstdio>
#include <iostream>
#include <sstream>
#include "core.h"
using namespace board;

static std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> out; std::string cell; std::istringstream in(line);
  while (std::getline(in, cell, '\t')) out.push_back(cell);
  return out;
}

int main() {
  static const char* COLS[] = {"Broad","13th","12th","11th","10th","9th","8th","7th","6th","5th","4th","3rd","2nd","Front"};
  const std::vector<Zone> zones = {
    {"64", 0, -1.0f, 13.4f, -0.6f, 1.5f, NAN, 0.0f},
    {"57", 'S', 9.5f, 11.8f, -0.45f, 1.3f, NAN, 0.0f},
    {"57", 0, 10.2f, 11.2f, 5.5f, 9.5f, 10.5f, NAN}};
  std::string line;
  int on = 0, off = 0;
  std::puts("BUS LAMPS");
  std::vector<std::string> detours;
  auto name = [&](int lamp) {
    float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
    return std::string(c == 10.5f || c == 11.5f ? "Moyamensing" : COLS[int(c)]) + " & " + ROW_FIT[int(r) - FIRST_ROW].name;
  };
  std::vector<std::string> all;
  while (std::getline(std::cin, line)) all.push_back(line);
  for (int pass = 0; pass < 1; pass++) {          // once as the board ships (blink on two-way streets only), once blinking everywhere
   if (pass) { std::puts("\nWITH lead_two_way_only OFF, lamps ahead would be:"); }
   int n = 0;
   for (const std::string& row : all) {
    auto f = split(row); f.resize(7);
    if (f[0] == "DET") {
      if (pass) continue;
      bool lit = !isStopNotice(f[4].c_str()) && (locationOnBoard(f[2].c_str()) || locationOnBoard(f[3].c_str()));
      detours.push_back(std::string(lit ? "  LAMP ON   " : "  ignored   ") + "route " + f[1] + ": " + f[2] + " -> " + f[3]);
      continue;
    }
    Vehicle v; v.id = std::to_string(n++); v.slot = 0; v.dir = dirLetter(f[2].c_str());
    for (int k = 0; k < NUM_SLOTS; k++) if (f[1] == SLOT_ROUTE[k]) v.slot = k;
    v.pos = busToGrid(std::stod(f[3]), std::stod(f[4]), f[1], v.dir, zones);
    if (!f[6].empty()) v.heading = headingLetter(std::stof(f[6]));
    v.nextLamp = cornerToLamp(f[5].c_str());
    Tracker t; t.twoWayOnly = false; t.update(v.slot, {v}, 1000);
    int lamp = t.lampOf(v.id), lead = t.leadOf(v.id);
    if (pass) {
      if (lead >= 0) std::printf("  route %-3s %-24s -> %s\n", f[1].c_str(), lamp >= 0 ? name(lamp).c_str() : "(no bus lamp)", name(lead).c_str());
      continue;
    }
    if (lamp < 0 && lead < 0) { off++; continue; }
    if (lamp >= 0) on++; else off++;
    std::printf("  route %-3s %-10s -> %-24s blink: %-24s (SEPTA next stop: %s)\n", f[1].c_str(), f[2].c_str(),
                lamp >= 0 ? name(lamp).c_str() : "(NO BUS LAMP)", lead >= 0 ? name(lead).c_str() : "-", f[5].c_str());
   }
  }
  std::printf("  %d buses on the board, %d elsewhere on their routes\n", on, off);
  std::puts("\nDETOUR NOTICES");
  for (auto& d : detours) std::puts(d.c_str());
}
