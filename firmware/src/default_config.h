// Settings the board starts with. They can be changed later on the board's
// settings page without re-flashing; that copy is kept in the board's storage.
#pragma once
static const char DEFAULT_CONFIG[] = R"json({
  "brightness": 140,
  "tail_level": 28,
  "min_per_block": 0.75,
  "fetch_seconds": 24,
  "hidden_before": [],
  "routes": [
    {"id": "4",  "color": "ff9a2e"},
    {"id": "7",  "color": "f4f1ea"},
    {"id": "29", "color": "ff5a3c"},
    {"id": "45", "color": "45d6d6"},
    {"id": "47", "color": "ffd23c"},
    {"id": "57", "color": "4da3ff"},
    {"id": "64", "color": "e06bd8"},
    {"id": "79", "color": "5fd06a"}
  ],
  "zones": [
    {"route": "64", "dir": "",  "c0": -1,   "c1": 13.4, "r0": -1,  "r1": 1.5, "to_row": 0},
    {"route": "57", "dir": "S", "c0": 9.5,  "c1": 11.8, "r0": -1,  "r1": 1.3, "to_row": 0},
    {"route": "57", "dir": "",  "c0": 10.2, "c1": 11.2, "r0": 5.5, "r1": 9.5, "to_col": 10.5}
  ],
  "countdown": [
    {"route": "29", "dir": "E", "stop": [9, 7],    "path": [[-0.3, 7], [13, 7]]},
    {"route": "29", "dir": "W", "stop": [9, 6],    "path": [[13.5, 6], [-0.3, 6]]},
    {"route": "57", "dir": "N", "stop": [10.5, 7], "path": [[12, 11.5], [12, 11], [10, 11], [10, 10], [10.5, 9], [10.5, 6], [11, 5], [11, -0.3]]},
    {"route": "57", "dir": "S", "stop": [10.5, 7], "path": [[10, -0.3], [10, 0], [11.5, 0], [11, 3], [11, 5], [10.5, 6], [10.5, 9], [10, 10], [10, 11.5]]},
    {"route": "47", "dir": "N", "stop": [7, 7],    "path": [[7, 11.5], [7, -0.3]]},
    {"route": "47", "dir": "S", "stop": [6, 7],    "path": [[6, -0.3], [6, 11.5]]}
  ]
})json";
