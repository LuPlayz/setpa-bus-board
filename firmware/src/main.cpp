// Bus lamp board: fetches live SEPTA bus positions over Wi-Fi and lights the
// lamp at each bus's corner, a dim tail lamp behind it, and a lamp in the printed
// key for any route on detour. All board logic lives in core/core.h.
//
// Two things run side by side: loop() drives the lamps and the settings page, and a
// separate task talks to SEPTA. A slow or stuck request can therefore never freeze the lamps.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFiManager.h>
#include <ArduinoJson.h>
#include <FastLED.h>
#include "core/core.h"
#include "default_config.h"
#include "version.h"

#ifndef LED_PIN
#define LED_PIN 16
#endif
#ifndef LED_ORDER
#define LED_ORDER RGB
#endif

using board::NUM_LAMPS; using board::NUM_STREET; using board::NUM_SLOTS;

static const int MAX_LEDS = 300;                 // lamps plus any unused pixels tucked behind the panel
static const char* CONFIG_PATH = "/config.json";
static const board::Color AMBER = {255, 100, 0};
// New software is published here; see tools/release.py.
static const char* UPDATE_BASE = "https://raw.githubusercontent.com/LuPlayz/setpa-bus-board/main/firmware/release/";

struct Config {
  uint8_t brightness = 140, tailLevel = 28, blinkLevel = 150;
  uint16_t blinkMs = 1000;
  String ledDriver = "auto";                      // which of the lamp library's signal drivers to use: auto, rmt, spi or i2s
  uint16_t fetchSeconds = 30;
  bool autoUpdate = true;                        // install new software from UPDATE_BASE by itself
  bool blinkOffset = false;                      // each bus's lamp ahead blinks on its own beat instead of all together
  bool dimPulse = true;                          // the dim lamp breathes from off up to tail_level, so it cannot be mistaken for a bus
  bool dimAhead = true;                          // dim lamp shows the corner ahead of each bus (true) or the one behind (false)
  String routeId[NUM_SLOTS];
  board::Color color[NUM_SLOTS] = {};
  std::vector<board::Zone> zones;
  std::vector<uint16_t> hiddenBefore;            // lamp numbers that have one unused pixel wired in before them
};

static Config cfg;
static CRGB leds[MAX_LEDS];
static uint16_t physical[NUM_LAMPS];             // lamp number -> position in the LED chain
static board::Tracker tracker;
static std::vector<board::Vehicle> buses[NUM_SLOTS];
static bool detour[NUM_SLOTS] = {};
static uint8_t failCount[NUM_SLOTS] = {};
static uint32_t lastOkMs = 0, lastRenderMs = 0, testUntilMs = 0, tick = 0;
static bool everOk = false;
static String lastError = "";
static String startNote = "";                   // why the board last started: power on, crash, or its own restart and the reason
static uint32_t lastErrorMs = 0, okCount = 0, errCount = 0, errRun = 0, restarts = 0, cfgGen = 0, wifiDownSince = 0;
static volatile bool updateCheckNow = false, updating = false;
static uint32_t lastUpdateCheckMs = 0;
static String updateNote = "not checked yet";
static WebServer server(80);
static WiFiClientSecure net;                     // one connection to SEPTA, kept open between requests; used only by the fetch task

// Everything above is shared between loop() and the fetch task. Hold the lock while touching it.
static SemaphoreHandle_t stateLock;
struct Guard {
  Guard() { xSemaphoreTake(stateLock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(stateLock); }
};

// ---------- configuration ----------

static board::Color parseColor(const char* hex) {
  uint32_t v = strtoul(hex ? hex : "0", nullptr, 16);
  return {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
}

static bool applyConfig(const String& json, String& error) {
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, json);
  if (e) { error = String("Not valid JSON: ") + e.c_str(); return false; }
  Config c;
  c.brightness = doc["brightness"] | 140;
  c.tailLevel = doc["tail_level"] | 28;
  c.blinkLevel = doc["blink_level"] | 150;
  c.blinkMs = max(200, doc["blink_ms"] | 1000);
  c.fetchSeconds = max(2 * NUM_SLOTS, int(doc["fetch_seconds"] | 30));   // at most one request to SEPTA every 2 seconds
  c.autoUpdate = doc["auto_update"] | true;
  c.dimPulse = doc["dim_pulse"] | true;
  c.blinkOffset = doc["blink_offset"] | false;
  c.ledDriver = String(doc["led_driver"] | "auto"); c.ledDriver.toLowerCase();
  tracker.twoWayOnly = doc["lead_two_way_only"] | false;
  c.dimAhead = strcmp(doc["dim_lamp"] | "ahead", "behind") != 0;
  // Each route's detour lamp sits beside its printed number in the key, so routes go by number, not by order.
  for (int s = 0; s < NUM_SLOTS; s++) c.color[s] = {255, 255, 255};
  for (JsonObject r : doc["routes"].as<JsonArray>()) {
    const char* id = r["id"] | "";
    int s = 0;
    while (s < NUM_SLOTS && strcmp(board::SLOT_ROUTE[s], id)) s++;
    if (s == NUM_SLOTS) { error = String("Route ") + id + " is not printed on this board."; return false; }
    c.routeId[s] = id;
    c.color[s] = parseColor(r["color"] | "ffffff");
  }
  for (JsonObject z : doc["zones"].as<JsonArray>()) {
    board::Zone zone;
    zone.route = (const char*)(z["route"] | "");
    zone.dir = board::dirLetter(z["dir"] | "");
    zone.c0 = z["c0"] | -99.0f; zone.c1 = z["c1"] | 99.0f;
    zone.r0 = z["r0"] | -99.0f; zone.r1 = z["r1"] | 99.0f;
    zone.toCol = z["to_col"].isNull() ? NAN : z["to_col"].as<float>();
    zone.toRow = z["to_row"].isNull() ? NAN : z["to_row"].as<float>();
    c.zones.push_back(zone);
  }
  for (JsonVariant h : doc["hidden_before"].as<JsonArray>()) c.hiddenBefore.push_back(h.as<uint16_t>());
  if (NUM_LAMPS + (int)c.hiddenBefore.size() > MAX_LEDS) { error = "Too many hidden pixels."; return false; }

  Guard g;
  cfg = c;
  for (int lamp = 0; lamp < NUM_LAMPS; lamp++) {
    int shift = 0;
    for (uint16_t h : cfg.hiddenBefore) if (h <= lamp) shift++;
    physical[lamp] = lamp + shift;
  }
  tracker.clear();
  for (int s = 0; s < NUM_SLOTS; s++) { buses[s].clear(); detour[s] = false; failCount[s] = 0; }
  tick = 0;
  cfgGen++;                                      // a fetch that started under the old settings is thrown away
  return true;
}

static String readConfigFile() {
  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f) return String(DEFAULT_CONFIG);
  String s = f.readString(); f.close();
  return s.length() ? s : String(DEFAULT_CONFIG);
}

// Settings saved on the board outlive software updates. When an update changes how the lamps are wired
// (a higher "layout_rev" in the built-in settings), carry that part over and leave everything else alone.
static void migrateSavedConfig() {
  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f) return;
  String text = f.readString(); f.close();
  JsonDocument saved, builtIn;
  if (deserializeJson(saved, text) || deserializeJson(builtIn, DEFAULT_CONFIG)) return;
  int have = saved["layout_rev"] | 0, want = builtIn["layout_rev"] | 0;
  if (have >= want) return;
  saved["hidden_before"] = builtIn["hidden_before"];
  saved["layout_rev"] = want;
  File out = LittleFS.open(CONFIG_PATH, "w");
  if (!out) return;
  serializeJsonPretty(saved, out);
  out.close();
}

// ---------- SEPTA ----------

static double number(JsonVariant v) {            // SEPTA sends some numbers as text
  return v.is<const char*>() ? atof(v.as<const char*>()) : v.as<double>();
}

static void noteError(const String& what) {
  Guard g;
  lastError = what; lastErrorMs = millis(); errCount++; errRun++;
}

// One HTTP client for the life of the board. It has to outlive each request: an HTTP client that is
// thrown away closes the connection with it, and a new secure handshake every few seconds wears the board down.
static HTTPClient http;

static bool httpGet(const String& url, String& body, String& error) {
  http.setReuse(true);                           // keep the secure connection open: one handshake serves many requests
  http.setConnectTimeout(6000);
  http.setTimeout(8000);
  String memory = ", " + String(ESP.getFreeHeap() / 1024) + " KB free";
  if (!http.begin(net, url)) { error = "could not connect" + memory; http.end(); net.stop(); return false; }
  int code = http.GET();
  if (code != 200) {
    error = (code < 0 ? "connection: " + HTTPClient::errorToString(code) : "HTTP " + String(code)) + memory;
    http.end(); net.stop();                      // start from a fresh connection next time
    return false;
  }
  body = http.getString();
  http.end();                                    // leaves the connection open for the next request
  if (!body.length()) { error = "empty reply" + memory; net.stop(); return false; }
  return true;
}

// Fetch one route's buses. Runs in the fetch task; takes the lock only to read settings and to store the result.
static bool fetchBuses(int slot, const String& routeId, uint32_t gen) {
  String body, error;
  if (!httpGet("https://www3.septa.org/api/TransitView/index.php?route=" + routeId, body, error)) { noteError(error); return false; }
  JsonDocument filter;
  JsonObject f = filter["bus"][0].to<JsonObject>();
  f["lat"] = true; f["lng"] = true; f["VehicleID"] = true; f["label"] = true; f["Direction"] = true; f["heading"] = true; f["next_stop_name"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) { noteError("could not read bus data"); return false; }
  std::string route = routeId.c_str();
  std::vector<board::Zone> zones;
  { Guard g; zones = cfg.zones; }
  std::vector<board::Vehicle> list;
  for (JsonObject b : doc["bus"].as<JsonArray>()) {
    double lat = number(b["lat"]), lon = number(b["lng"]);
    if (lat == 0 || lon == 0) continue;
    board::Vehicle v;
    const char* id = b["VehicleID"] | (b["label"] | "");
    v.id = route + ":" + id;
    v.slot = slot;
    v.dir = board::dirLetter(b["Direction"] | "");
    if (!b["heading"].isNull()) v.heading = board::headingLetter(number(b["heading"]));
    v.pos = board::busToGrid(lon, lat, route, v.dir, zones);
    v.nextLamp = board::cornerToLamp(b["next_stop_name"] | "");
    list.push_back(v);
  }
  Guard g;
  if (gen != cfgGen) return false;               // settings changed while we were fetching
  buses[slot] = list;
  tracker.update(slot, list, millis());
  everOk = true; lastOkMs = millis(); failCount[slot] = 0; okCount++; errRun = 0;
  return true;
}

static void fetchDetour(int slot, const String& routeId, uint32_t gen) {
  String body, error;                            // SEPTA's detour feed rejects some routes (63); that is not a fault worth reporting
  if (!httpGet("https://www3.septa.org/api/BusDetours/index.php?route=" + routeId, body, error)) return;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  bool any = false;
  for (JsonObject r : doc.as<JsonArray>())
    for (JsonObject d : r["route_info"].as<JsonArray>()) {      // count only reroutes that touch streets on the board
      if (board::isStopNotice(d["current_message"] | "")) continue;
      if (board::locationOnBoard(d["start_location"] | "") || board::locationOnBoard(d["end_location"] | "")) any = true;
    }
  Guard g;
  if (gen == cfgGen) detour[slot] = any;
}

// Look for newer software and install it. Runs in the fetch task. On success the board restarts into the new build.
static void checkForUpdate() {
  auto note = [](const String& text) { Guard g; updateNote = text; lastOkMs = millis(); };   // also holds off the no-data restart
  http.end(); net.stop();                        // free the SEPTA connection's memory for this
  WiFiClientSecure gh;
  gh.setInsecure();
  gh.setHandshakeTimeout(10);
  int latest = 0;
  {
    HTTPClient h;
    h.setConnectTimeout(6000); h.setTimeout(8000);
    if (!h.begin(gh, String(UPDATE_BASE) + "version.txt")) { note("could not reach the update site"); return; }
    int code = h.GET();
    if (code != 200) { note("could not check: " + (code < 0 ? HTTPClient::errorToString(code) : "HTTP " + String(code))); return; }
    latest = h.getString().toInt();
  }
  gh.stop();
  if (latest <= FW_VERSION) { note("up to date (checked " + String(millis() / 60000) + " min after start)"); return; }
  note("installing version " + String(latest));
  updating = true;
  delay(400);                                    // let loop() show the update lamp and stop driving the LEDs
  httpUpdate.rebootOnUpdate(true);
  httpUpdate.update(gh, String(UPDATE_BASE) + "firmware.bin");
  updating = false;                              // only reached if it failed
  note("update to version " + String(latest) + " failed: " + httpUpdate.getLastErrorString());
}

// One route per turn, so all routes refresh once every fetch_seconds.
static void fetchTask(void*) {
  uint32_t lastTurn = 0;
  for (;;) {
    uint32_t interval, gen, turn; int slot = 0; String routeId; bool detours = false, due, check;
    {
      Guard g;                                   // a minute after starting, then every six hours, or when asked
      uint32_t now = millis();
      check = updateCheckNow || (cfg.autoUpdate && (lastUpdateCheckMs ? now - lastUpdateCheckMs > 21600000u : now > 60000u));
    }
    if (check && WiFi.status() == WL_CONNECTED) {
      updateCheckNow = false; lastUpdateCheckMs = millis() | 1;
      checkForUpdate();
    }
    {
      Guard g;
      interval = cfg.fetchSeconds * 1000u / NUM_SLOTS;
      due = tick == 0 || millis() - lastTurn >= interval;
      if (due && WiFi.status() == WL_CONNECTED) {
        turn = tick++; slot = turn % NUM_SLOTS; routeId = cfg.routeId[slot]; gen = cfgGen;
        detours = turn % (NUM_SLOTS * 25) < (uint32_t)NUM_SLOTS;      // detours: at start, then about every 12 minutes
      } else due = false;
    }
    if (!due) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
    lastTurn = millis();
    if (!routeId.length()) continue;
    if (!fetchBuses(slot, routeId, gen)) {
      Guard g;
      if (gen == cfgGen && ++failCount[slot] > 6) { buses[slot].clear(); tracker.update(slot, {}, millis()); }
    }
    if (detours) fetchDetour(slot, routeId, gen);
  }
}

// ---------- lamps ----------

static String driverApplied = "", driverNote = "";
// Use the signal driver the settings ask for. "auto" leaves the library's own choice alone.
static void applyLedDriver() {
  String want; { Guard g; want = cfg.ledDriver; }
  if (want == driverApplied) return;
  driverApplied = want;
  bool ok = true;
  if (want == "rmt") ok = FastLED.setExclusiveDriver(fl::Bus::RMT);
  else if (want == "spi") ok = FastLED.setExclusiveDriver(fl::Bus::SPI);
  else if (want == "i2s") ok = FastLED.setExclusiveDriver(fl::Bus::FLEX_IO);
  else if (want != "auto") ok = false;
  driverNote = want + (ok ? "" : " (not available: left as it was)");
}


static CRGB crgb(board::Color c) { return CRGB(c.r, c.g, c.b); }
// Brightness is applied here, once, rather than by FastLED on top: two rounds of scaling made dim colours drift.
static void setRaw(uint16_t lamp, board::Color c) { leds[physical[lamp]] = crgb(c); }
static void setLamp(uint16_t lamp, board::Color c) { setRaw(lamp, board::scale(c, cfg.brightness)); }

static void render() {
  Guard g;                                       // take the lock first: the time must be read after any update that was in progress,
  uint32_t now = millis();                       // or "time since the last good answer" comes out negative and the board blanks for a frame
  fill_solid(leds, MAX_LEDS, CRGB::Black);

  if (now < testUntilMs) {                       // wiring check: every lamp dim, one bright lamp running down the chain
    for (int i = 0; i < NUM_LAMPS; i++) setLamp(i, {12, 12, 12});
    setLamp((now / 200) % NUM_LAMPS, {255, 255, 255});
    return;
  }

  bool stale = !everOk || (now > lastOkMs && now - lastOkMs > 120000u);
  if (stale) {                                   // no live data: show no buses, pulse the home lamp
    uint8_t level = 70 + (sin8(now / 12) >> 1);
    setLamp(board::STREET_LAMPS[board::HOME_STREET_INDEX].led, board::scale(AMBER, level));
  } else {
    board::Color street[NUM_STREET];
    uint8_t dim = scale8(cfg.brightness, cfg.tailLevel);
    if (cfg.dimPulse)                            // a slow steady blink: on for blink_ms, off for blink_ms
      dim = !cfg.blinkOffset && (now / cfg.blinkMs) % 2 ? 0 : scale8(cfg.brightness, cfg.blinkLevel);
    tracker.render(cfg.color, cfg.brightness, dim, now, street, cfg.dimAhead,
                   cfg.dimPulse && cfg.blinkOffset ? cfg.blinkMs : 0);
    for (int i = 0; i < NUM_STREET; i++) setRaw(board::STREET_LAMPS[i].led, street[i]);
    for (int s = 0; s < NUM_SLOTS; s++)          // key: a route's lamp is lit only while it is on detour
      if (cfg.routeId[s].length() && detour[s]) setLamp(board::DETOUR_LED[s], AMBER);
  }
}

// ---------- what the board is showing, bus by bus (for checking it against the lamps) ----------

static String htmlEscape(const String& s);
static String cornerName(int lamp) {
  static const char* COLS[] = {"Broad", "13th", "12th", "11th", "10th", "9th", "8th", "7th", "6th", "5th", "4th", "3rd", "2nd", "Front"};
  if (lamp < 0) return "-";
  float c = board::STREET_LAMPS[lamp].col; int r = int(board::STREET_LAMPS[lamp].row) - board::FIRST_ROW;
  String name = c != int(c) ? String("Moyamensing") : String(COLS[int(c)]);
  String row = board::ROW_FIT[r].name; row.toLowerCase(); row.setCharAt(0, toupper(row[0]));
  return name + " & " + row;
}

static void handleBuses() {
  String h = F("<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'><title>Buses</title>"
               "<style>body{font:14px system-ui;margin:16px}td,th{padding:3px 8px;text-align:left;border-bottom:1px solid #ccc}</style>"
               "<h2>Buses on the map right now</h2><table><tr><th>Route</th><th>Bus</th><th>Solid lamp</th><th>Blinking lamp</th><th>Why no blink</th></tr>");
  {
    Guard g;
    for (int s = 0; s < NUM_SLOTS; s++) for (const board::Vehicle& v : buses[s]) {
      int lamp = tracker.lampOf(v.id), lead = tracker.leadOf(v.id);
      if (lamp < 0 && lead < 0) continue;
      String why = "";
      if (lead < 0) why = board::onRoute(s, lamp) ? "end of its line on the map, or direction unknown" : "off its line, direction unknown";
      else for (int t = 0; t < NUM_SLOTS; t++) for (const board::Vehicle& o : buses[t])
        if (o.id != v.id && tracker.lampOf(o.id) == lead) why = "hidden: another bus is on that corner";
      h += "<tr><td>" + htmlEscape(cfg.routeId[s]) + "</td><td>" + htmlEscape(String(v.id.c_str())) + " " + String(v.dir ? v.dir : '?') + "/" + String(v.heading ? v.heading : '?') +
           "</td><td>" + (lamp < 0 ? String("(outside the map)") : cornerName(lamp)) + "</td><td>" + cornerName(lead) + "</td><td>" + why + "</td></tr>";
    }
  }
  h += "</table><p>Version " + String(FW_VERSION) + ". <a href='/buses'>Refresh</a> &nbsp; <a href='/'>Back</a></p>";
  server.send(200, "text/html", h);
}

// ---------- settings page ----------

static String htmlEscape(const String& s) {
  String o; o.reserve(s.length() + 64);
  for (char ch : s) {
    if (ch == '&') o += "&amp;"; else if (ch == '<') o += "&lt;"; else if (ch == '>') o += "&gt;"; else o += ch;
  }
  return o;
}

static String ago(uint32_t ms) {
  uint32_t sec = ms / 1000;
  if (sec < 120) return String(sec) + " s";
  if (sec < 7200) return String(sec / 60) + " min";
  return String(sec / 3600) + " h";
}

static void handleRoot() {
  String config = readConfigFile();
  String h = F("<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'><title>Bus board</title>"
               "<style>body{font:16px system-ui;margin:24px;max-width:760px}textarea{width:100%;height:420px;font:13px monospace}"
               "td{padding:2px 14px 2px 0}button{font:16px system-ui;padding:8px 16px}.dim{color:#777}</style><h1>Bus board</h1><table>");
  {
    Guard g;
    uint32_t now = millis();
    if (now < testUntilMs) h += "<tr><td>Lamp wiring check</td><td>running, " + String((testUntilMs - now) / 1000) + " s left</td></tr>";
    h += "<tr><td>Live data</td><td>" + (everOk ? ago(now - lastOkMs) + " ago" : String("none yet")) + "</td></tr>";
    h += "<tr><td>Buses on the map now</td><td>" + String(tracker.onBoard()) + " of " + String(tracker.count()) + " running on these routes</td></tr>";
    for (int s = 0; s < NUM_SLOTS; s++)
      if (cfg.routeId[s].length())
        h += "<tr><td>Route " + htmlEscape(cfg.routeId[s]) + "</td><td>" + String(buses[s].size()) + " in service" + (detour[s] ? ", detour reported" : "") + "</td></tr>";
    if (lastError.length()) h += "<tr><td>Last problem</td><td>" + htmlEscape(lastError) + ", " + ago(now - lastErrorMs) + " ago</td></tr>";
    h += "<tr class=dim><td>Software</td><td>version " + String(FW_VERSION) + ", " + htmlEscape(updateNote) + "</td></tr>";
    h += "<tr class=dim><td>Requests to SEPTA</td><td>" + String(okCount) + " worked, " + String(errCount) + " failed (" + String(errRun) + " in a row)</td></tr>";
    h += "<tr class=dim><td>Last start</td><td>" + htmlEscape(startNote) + "</td></tr>";
    {
      String d = "setting: " + driverNote + "; available:";
      for (const auto& info : FastLED.getDriverInfos()) d += " " + String(info.name.c_str()) + " (priority " + String(info.priority) + (info.enabled ? ", on)" : ", off)");
      h += "<tr class=dim><td>Lamp signal driver</td><td>" + htmlEscape(d) + "</td></tr>";
    }
    h += "<tr class=dim><td>Running for</td><td>" + ago(now) + "</td></tr>";
    h += "<tr class=dim><td>Wi-Fi signal</td><td>" + String(WiFi.RSSI()) + " dBm</td></tr>";
    h += "<tr class=dim><td>Free memory</td><td>" + String(ESP.getFreeHeap() / 1024) + " KB (lowest " + String(ESP.getMinFreeHeap() / 1024) + " KB)</td></tr>";
  }
  h += F("</table><p><a href='/test'>Run the lamp wiring check (2 minutes)</a> &nbsp; <a href='/stoptest'>Stop the check</a> &nbsp; <a href='/update'>Check for new software now</a> &nbsp; <a href='/buses'>List of buses and lamps</a></p><h2>Settings</h2>"
         "<form method=post action=/save><textarea name=config>");
  h += htmlEscape(config);
  h += F("</textarea><p><button>Save</button></p></form>"
         "<form method=post action=/defaults><p><button>Restore the original settings</button></p></form>");
  server.send(200, "text/html", h);
}

static void handleSave() {
  String json = server.arg("config"), error;
  if (!applyConfig(json, error)) {
    server.send(400, "text/plain", "Not saved. " + error);
    applyConfig(readConfigFile(), error);
    return;
  }
  File f = LittleFS.open(CONFIG_PATH, "w");
  if (f) { f.print(json); f.close(); }
  server.sendHeader("Location", "/"); server.send(303);
}

static void handleDefaults() {
  LittleFS.remove(CONFIG_PATH);
  String error; applyConfig(String(DEFAULT_CONFIG), error);
  server.sendHeader("Location", "/"); server.send(303);
}

// ---------- setup and loop ----------

void setup() {
  Serial.begin(115200);
  stateLock = xSemaphoreCreateMutex();
  FastLED.addLeds<WS2811, LED_PIN, LED_ORDER>(leds, MAX_LEDS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, 4000);
  FastLED.setDither(DISABLE_DITHER);             // dithering flickers each colour channel separately; on dim lamps that reads as blinking hues
  LittleFS.begin(true);
  migrateSavedConfig();
  {                                              // why did we start? the chip's own reason, plus the note left before a deliberate restart
    esp_reset_reason_t r = esp_reset_reason();
    startNote = r == ESP_RST_POWERON ? "power on" : r == ESP_RST_BROWNOUT ? "power dipped too low (brownout)" : r == ESP_RST_PANIC ? "software crash" :
                r == ESP_RST_SW ? "restarted itself" : (r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT) ? "watchdog: the software hung" : "other (" + String(int(r)) + ")";
    File f = LittleFS.open("/restart.txt", "r");
    if (f) { String why = f.readString(); f.close(); if (r == ESP_RST_SW && why.length()) startNote += ": " + why; }
    LittleFS.remove("/restart.txt");
  }
  String error;
  if (!applyConfig(readConfigFile(), error)) applyConfig(String(DEFAULT_CONFIG), error);
  FastLED.setBrightness(255);
  setLamp(board::STREET_LAMPS[board::HOME_STREET_INDEX].led, {0, 0, 120});   // blue home lamp: waiting for Wi-Fi
  FastLED.show();

  WiFiManager wm;                                // first run: join the "BusBoard-Setup" network to enter Wi-Fi details
  wm.setConfigPortalTimeout(180);                // Wi-Fi known but not reachable (router restarting): try again, do not wait forever
  if (!wm.autoConnect("BusBoard-Setup")) ESP.restart();
  WiFi.setAutoReconnect(true);
  MDNS.begin("busboard");                        // settings page at http://busboard.local

  net.setInsecure();                             // public read-only data; no certificate pinning
  net.setHandshakeTimeout(10);                   // seconds

  server.on("/", HTTP_GET, handleRoot);
  server.on("/buses", HTTP_GET, handleBuses);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/defaults", HTTP_POST, handleDefaults);
  server.on("/test", HTTP_GET, []() { testUntilMs = millis() + 120000u; server.sendHeader("Location", "/"); server.send(303); });
  server.on("/update", HTTP_GET, []() { updateCheckNow = true; server.sendHeader("Location", "/"); server.send(303); });
  server.on("/stoptest", HTTP_GET, []() { testUntilMs = 0; server.sendHeader("Location", "/"); server.send(303); });
  server.begin();

  xTaskCreatePinnedToCore(fetchTask, "septa", 16384, nullptr, 1, nullptr, 0);
}

void loop() {
  server.handleClient();
  uint32_t now = millis();

  static bool updateShown = false;
  if (updating) {                                // installing new software: home lamp blue, and leave the LEDs alone meanwhile
    if (!updateShown) {
      fill_solid(leds, MAX_LEDS, CRGB::Black);
      setLamp(board::STREET_LAMPS[board::HOME_STREET_INDEX].led, {0, 0, 160});
      FastLED.show();
      updateShown = true;
    }
    delay(20);
    return;
  }
  updateShown = false;
  if (now - lastRenderMs >= 40) {                // 25 times a second, so the breathing lamps move smoothly
    lastRenderMs = now;
    render();
    applyLedDriver();
    FastLED.setBrightness(255);
    FastLED.show();
  }

  // Look after itself: if Wi-Fi has been gone for 3 minutes, or requests to SEPTA have failed for 90 seconds, start afresh.
  bool up = WiFi.status() == WL_CONNECTED;
  if (up) wifiDownSince = 0; else if (!wifiDownSince) wifiDownSince = now | 1;
  bool wifiLost = wifiDownSince && now - wifiDownSince > 180000u;
  uint32_t quietSince;
  { Guard g; quietSince = everOk ? lastOkMs : 0; }
  bool septaQuiet = up && now > quietSince && now - quietSince > 90000u && now > 90000u;
  if (wifiLost || septaQuiet) {                   // leave a note for the status page: why, and the last thing that went wrong
    String why = wifiLost ? "Wi-Fi was gone for 3 minutes" : "no answer from SEPTA for 90 seconds";
    { Guard g; why += ". Last problem: " + (lastError.length() ? lastError : String("none recorded")); }
    why += ". Wi-Fi signal " + String(WiFi.RSSI()) + " dBm, free memory " + String(ESP.getFreeHeap() / 1024) + " KB (lowest " + String(ESP.getMinFreeHeap() / 1024) + " KB), after running " + String(now / 60000) + " min";
    File f = LittleFS.open("/restart.txt", "w");
    if (f) { f.print(why); f.close(); }
    delay(200); ESP.restart();
  }
  delay(2);
}
