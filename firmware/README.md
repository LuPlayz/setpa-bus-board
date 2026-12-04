# Bus board firmware

Software for the ESP32 controller behind the lamp board. It joins your Wi-Fi,
asks SEPTA where the buses are about every 24 seconds, and lights the lamps.

## What it does

- **Bus lamps:** each bus lights the lamp at its nearest corner in its route's
  colour, with a dim "tail" lamp on the corner it just left. Two buses on one
  corner take turns.
- **Route key:** one lamp per route, always on in that route's colour.
- **Detour lamps:** amber when SEPTA reports a reroute that names a corner on
  the board. Closed-stop notices and detours elsewhere on the route are ignored.
- **Countdown rows:** one amber lamp per home stop, stepping 20+, 20, 15, 10,
  6, 4, 2, DUE. The time is SEPTA's scheduled running time from wherever the
  nearest approaching bus is now, including buses far outside the map. A bus
  that still has to reach its terminus and turn round is shown with a minimum
  time. No lamp means no bus is on its way.
- **No data:** if nothing has arrived for two minutes, the bus lamps go dark
  and the home lamp pulses amber.

## Status

The board logic in `src/core/core.h` is tested on a computer against real SEPTA
stop coordinates (`test/test_core.cpp`). The rest (`src/main.cpp`: Wi-Fi,
fetching, the lamps, the settings page) has not been run on a board yet, and
the SEPTA response formats are written from memory. Expect to adjust it on
first power-up.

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

The LED chain starts at the top-right corner (Front & Washington) and snakes
down the map row by row, then through the two route-key rows, then the six
countdown rows, ending at the bottom right. `board/lamps.json` (for the 24 × 36 in board) gives every
lamp's position and its number in the chain (`led`).

If a gap between two lamps is longer than the wire between pixels, leave an
unused pixel tucked behind the panel and list the lamp that follows it under
`hidden_before` in the settings.

## Changing routes, colours and stops

Everything is on the settings page as one block of settings:

- `routes`: the eight key slots, in order, each with a route number and colour.
- `countdown`: the six rows. Each has a route and one or two `legs`: lists of
  stops on the way to the home stop as longitude, latitude and scheduled
  minutes away. Do not write these by hand; `tools/gen_config.py` builds them
  from SEPTA's schedule data and prints a block to paste in.
- `zones`: corrections for streets that position alone cannot tell apart
  (Washington vs Ellsworth, Moyamensing vs 3rd and 4th).
- `brightness`, `tail_level`, `fetch_seconds`.

## Tests

    g++ -std=c++17 -I firmware/src/core firmware/test/test_core.cpp -o /tmp/test_core && /tmp/test_core

After changing the board layout, regenerate the lamp table:

    python3 board/make_board.py && python3 firmware/tools/gen_board_data.py
