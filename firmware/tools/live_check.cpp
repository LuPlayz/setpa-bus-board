// Reads "route dir lon lat next_stop" lines (tab-separated) and prints the lamp each bus would light.
// Used by tools/live_check.py to sanity-check the board logic against live SEPTA data.
#include <cstdio>
#include <iostream>
#include <sstream>
#include "core.h"
using namespace board;
int main() {
  static const char* COLS[] = {"Broad","13th","12th","11th","10th","9th","8th","7th","6th","5th","4th","3rd","2nd","Front"};
  static const char* ROWS[] = {"Washington","Ellsworth","Federal","Wharton","Reed","Dickinson","Tasker","Morris","Moore","Mifflin","McKean","Snyder"};
  const std::vector<Zone> zones = {
    {"64", 0, -1.0f, 13.4f, -1.0f, 1.5f, NAN, 0.0f},
    {"57", 'S', 9.5f, 11.8f, -1.0f, 1.3f, NAN, 0.0f},
    {"57", 0, 10.2f, 11.2f, 5.5f, 9.5f, 10.5f, NAN}};
  std::string line; int on = 0, off = 0;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line); std::string route, dir, next; double lon, lat;
    std::getline(in, route, '\t'); std::getline(in, dir, '\t'); in >> lon; in.ignore(); in >> lat; in.ignore(); std::getline(in, next);
    Pt p = busToGrid(lon, lat, route, dirLetter(dir.c_str()), zones);
    int lamp = snapToLamp(p);
    if (lamp < 0) { off++; continue; }
    on++;
    float c = STREET_LAMPS[lamp].col, r = STREET_LAMPS[lamp].row;
    std::printf("route %-3s %-10s grid %5.2f,%5.2f -> %s & %s   (SEPTA says next stop: %s)\n", route.c_str(), dir.c_str(), p.c, p.r,
                c == 10.5f ? "Moyamensing" : COLS[int(c)], ROWS[int(r)], next.c_str());
  }
  std::printf("%d buses on the board, %d elsewhere on their routes\n", on, off);
}
