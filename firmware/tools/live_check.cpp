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
  while (std::getline(std::cin, line)) {
    auto f = split(line); f.resize(6);
    if (f[0] == "DET") {
      bool lit = !isStopNotice(f[4].c_str()) && (locationOnBoard(f[2].c_str()) || locationOnBoard(f[3].c_str()));
      detours.push_back(std::string(lit ? "  LAMP ON   " : "  ignored   ") + "route " + f[1] + ": " + f[2] + " -> " + f[3]);
      continue;
    }
    Vehicle v; v.id = std::to_string(on + off); v.slot = 0; v.dir = dirLetter(f[2].c_str());
    v.pos = busToGrid(std::stod(f[3]), std::stod(f[4]), f[1], v.dir, zones);
    int lamp = snapToLamp(v.pos);
    if (lamp < 0) { off++; continue; }
    on++;
    float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
    std::printf("  route %-3s %-10s -> %s & %s   (SEPTA next stop: %s)\n", f[1].c_str(), f[2].c_str(),
                c == 10.5f ? "Moyamensing" : COLS[int(c)], ROW_FIT[int(r) - FIRST_ROW].name, f[5].c_str());
  }
  std::printf("  %d buses on the board, %d elsewhere on their routes\n", on, off);
  std::puts("\nDETOUR NOTICES");
  for (auto& d : detours) std::puts(d.c_str());
}
