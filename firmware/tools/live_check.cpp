// Helper for tools/live_check.py: runs live SEPTA data through the board logic and prints what the board would show.
// argv[1]: countdown legs ("ROW route stop" / "LEG dir" / "PT lon lat minutes", tab-separated)
// stdin:   "BUS route dir lon lat next_stop" and "DET route start end message" lines, tab-separated
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include "core.h"
using namespace board;

static std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> out; std::string cell; std::istringstream in(line);
  while (std::getline(in, cell, '\t')) out.push_back(cell);
  return out;
}

int main(int, char** argv) {
  static const char* COLS[] = {"Broad","13th","12th","11th","10th","9th","8th","7th","6th","5th","4th","3rd","2nd","Front"};
  static const char* ROWS[] = {"Washington","Ellsworth","Federal","Wharton","Reed","Dickinson","Tasker","Morris","Moore","Mifflin","McKean","Snyder"};
  static const char* STEPS[] = {"20+", "20", "15", "10", "6", "4", "2", "DUE"};
  const std::vector<Zone> zones = {
    {"64", 0, -1.0f, 13.4f, -1.0f, 1.5f, NAN, 0.0f},
    {"57", 'S', 9.5f, 11.8f, -1.0f, 1.3f, NAN, 0.0f},
    {"57", 0, 10.2f, 11.2f, 5.5f, 9.5f, 10.5f, NAN}};

  std::vector<CountRow> rows; std::vector<std::string> rowName;
  std::ifstream legs(argv[1]); std::string line;
  while (std::getline(legs, line)) {
    auto f = split(line);
    if (f[0] == "ROW") { rows.push_back({f[1].substr(0, f[1].find(' ')), {}}); rowName.push_back(f[1] + " to " + f[2]); }
    else if (f[0] == "LEG") rows.back().legs.push_back({f[1][0], {}});
    else if (f[0] == "PT") rows.back().legs.back().pts.push_back({std::stod(f[1]), std::stod(f[2]), std::stof(f[3])});
  }

  std::map<std::string, std::vector<Vehicle>> byRoute; int on = 0, off = 0;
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
    v.lon = std::stod(f[3]); v.lat = std::stod(f[4]);
    v.pos = busToGrid(v.lon, v.lat, f[1], v.dir, zones);
    byRoute[f[1]].push_back(v);
    int lamp = snapToLamp(v.pos);
    if (lamp < 0) { off++; continue; }
    on++;
    float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
    std::printf("  route %-3s %-10s -> %s & %s   (SEPTA next stop: %s)\n", f[1].c_str(), f[2].c_str(),
                c == 10.5f ? "Moyamensing" : COLS[int(c)], ROWS[int(r)], f[5].c_str());
  }
  std::printf("  %d buses on the board, %d elsewhere on their routes\n\nCOUNTDOWN\n", on, off);
  for (size_t i = 0; i < rows.size(); i++) {
    float m = minutesToStop(rows[i], byRoute[rows[i].route]);
    int step = countdownStep(m);
    if (step < 0) std::printf("  %-38s no bus on its way: no lamp\n", rowName[i].c_str());
    else std::printf("  %-38s %5.1f min -> lamp %s\n", rowName[i].c_str(), m, STEPS[step]);
  }
  std::puts("\nDETOUR NOTICES");
  for (auto& d : detours) std::puts(d.c_str());
}
