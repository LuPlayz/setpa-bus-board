# Bus board firmware

Software for the ESP32 controller behind the lamp board. It joins your Wi-Fi,
asks SEPTA where the buses are about every 30 seconds, and lights the lamps.
The board is the 24 × 36 in map from South St to Oregon Ave, Broad to Front,
with ten printed routes: 4, 7, 29, 40, 45, 47, 57, 63, 64 and 79.

## What it does

- **Bus lamps:** each bus lights the lamp at its nearest corner in its route's
  colour, with a dim "tail" lamp on the corner it just left. Two buses on one
  corner take turns.
- **Detour lamps:** the printed key has one lamp per route. It lights amber
  when SEPTA reports a reroute that names a corner on the board. Closed-stop
  notices and detours elsewhere on the route are ignored. SEPTA's detour feed
  does not currently answer for route 63, so that lamp stays off.
- **Off the map:** buses more than half a block beyond the map edge (route 40
  westbound on Lombard, routes 7 and 29 on Columbus Blvd) are not shown.
- **No data:** if nothing has arrived for two minutes, the bus lamps go dark
  and the home lamp pulses amber.

## Status

The board logic in `src/core/core.h` is tested on a computer against real SEPTA
stop coordinates (`test/test_core.cpp`) and can be run against live SEPTA data
with `python3 firmware/tools/live_check.py`. The firmware compiles for the
ESP32. The rest (`src/main.cpp`: Wi-Fi, fetching, the lamps, the settings
page) has not been run on a board yet. Expect to adjust it on first power-up.

## Installing

1. Install [PlatformIO](https://platformio.org/install).
2. Check the two build settings in `platformio.ini`: `LED_PIN` (the pin the LED
   chain is wired to) and `LED_ORDER` (swap to `GRB` if red and green look
   swapped).
3. Plug the controller into a computer by USB and run `pio run -t upload`.

## First run

1. The home lamp glows blue and the board creates a Wi-Fi network called
   **BusBoard-Setup**. Join it from a phone and enter your home Wi-Fi details.
   The controller only joins 2.4 GHz networks.
2. Open `http://busboard.local` (or the board's IP address) for the status and
   settings page.
3. Use **Run the lamp wiring check** to confirm the chain: every lamp glows
   dimly and one bright lamp runs along the chain in wiring order.

## Wiring order

The LED chain starts on the right edge at Front & Washington, covers the top
half of the map (South St to Washington), then the bottom half down to Oregon,
comes back up the right side to Front & Snyder, and ends with the ten key lamps.
The printed guide (`board/bus-board-guide-24x36.pdf`) numbers every hole, and
`board/lamps.json` gives every lamp's position and its number in the chain
(`led`). 221 lamps plus 16 unused pixels: 237 pixels, five strings of 50.

If a gap between two lamps is longer than the wire between pixels, leave an
unused pixel tucked behind the panel and list the lamp that follows it under
`hidden_before` in the settings. The 16 gaps longer than 3 in are already listed.

## Changing colours and settings

Everything is on the settings page as one block of settings:

- `routes`: the ten printed routes, each with its colour. Remove a route to
  stop showing it.
- `zones`: corrections for streets that position alone cannot tell apart
  (Washington vs Ellsworth, Moyamensing vs 3rd and 4th).
- `brightness`, `tail_level`, `fetch_seconds` (20 or more).
- `lead_two_way_only` (default false): when true, the blinking lamp ahead of a bus shows only where its route runs both ways on one street (Broad, Moyamensing, Washington, Snyder, Oregon, Front), and at the map edge for a bus about to enter.
- `led_driver`: `auto`, `rmt`, `spi` or `i2s`. Which of the lamp library's signal drivers sends data to the lamps. Try another if lamps flash stray colours; the status page lists what is available.
- `blink_level` (0–255, as a share of a bus lamp) and `blink_ms`: the lamp ahead of a bus blinks on for `blink_ms` and off for `blink_ms`. `"dim_pulse": false` keeps it steady at `tail_level` instead.
- `blink_offset` (default false): when true, each bus's lamp ahead blinks on its own beat, so the lamps twinkle instead of blinking together.

## Updates over Wi-Fi

Once this software is on the board it keeps itself up to date. A minute after starting, and every six
hours after that, it looks at `firmware/release/version.txt` in the project's GitHub repository and
installs `firmware.bin` from the same folder if the number there is higher than its own. The home lamp
shows blue while it installs, and the board restarts into the new build. **Check for new software now**
on the settings page does the same on demand. Set `"auto_update": false` in the settings to turn the
automatic check off.

To publish a build: raise `FW_VERSION` in `src/version.h`, run `python3 firmware/tools/release.py`,
then commit and push `firmware/release/`.

## Tests

    g++ -std=c++17 -I firmware/src/core firmware/test/test_core.cpp -o /tmp/test_core && /tmp/test_core

After changing the board layout, regenerate the lamp table:

    python3 board/make_board.py && python3 firmware/tools/gen_board_data.py && python3 firmware/tools/gen_config.py
