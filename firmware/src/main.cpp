// Bus lamp board: fetches live SEPTA bus positions over Wi-Fi and lights the
// lamp at each bus's corner, a dim tail lamp behind it, the route key, detour
// lamps and the countdown rows. All board logic lives in core/core.h.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFiManager.h>
#include <ArduinoJson.h>
#include <FastLED.h>
#include "core/core.h"
#include "default_config.h"

#ifndef LED_PIN
#define LED_PIN 16
#endif
#ifndef LED_ORDER
#define LED_ORDER RGB
#endif

using board::NUM_LAMPS; using board::NUM_STREET; using board::NUM_SLOTS;
using board::NUM_COUNT_ROWS; using board::NUM_COUNT_STEPS;

static const int MAX_LEDS = 300;                 // lamps plus any unused pixels tucked behind the panel
static const char* CONFIG_PATH = "/config.json";
static const board::Color AMBER = {255, 150, 30};

struct Config {
  uint8_t brightness = 140, tailLevel = 28;
  uint16_t fetchSeconds = 24;
  String routeId[NUM_SLOTS];
  board::Color color[NUM_SLOTS] = {};
  std::vector<board::Zone> zones;
  std::vector<board::CountRow> rows;
  std::vector<uint16_t> hiddenBefore;            // lamp numbers that have one unused pixel wired in before them
};

static Config cfg;
static CRGB leds[MAX_LEDS];
static uint16_t physical[NUM_LAMPS];             // lamp number -> position in the LED chain
static board::Tracker tracker;
static std::vector<board::Vehicle> buses[NUM_SLOTS];
static bool detour[NUM_SLOTS] = {};
static uint8_t failCount[NUM_SLOTS] = {};
static uint32_t lastOkMs = 0, lastTickMs = 0, lastRenderMs = 0, testUntilMs = 0, tick = 0;
static bool everOk = false;
static String lastError = "";
static WebServer server(80);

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
  c.fetchSeconds = max(16, int(doc["fetch_seconds"] | 24));
  int n = 0;
  for (JsonObject r : doc["routes"].as<JsonArray>()) {
    if (n >= NUM_SLOTS) break;
    c.routeId[n] = String(r["id"] | "");
    c.color[n] = parseColor(r["color"] | "ffffff");
    n++;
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
  for (JsonObject r : doc["countdown"].as<JsonArray>()) {
    if ((int)c.rows.size() >= NUM_COUNT_ROWS) break;
    board::CountRow row;
    row.route = (const char*)(r["route"] | "");
    for (JsonObject l : r["legs"].as<JsonArray>()) {
      board::Leg leg;
      leg.dir = board::dirLetter(l["dir"] | "");
      for (JsonArray p : l["pts"].as<JsonArray>()) leg.pts.push_back({p[0] | 0.0, p[1] | 0.0, p[2] | 0.0f});
      if (leg.pts.size() >= 2) row.legs.push_back(leg);
    }
    if (row.legs.empty()) { error = "Each countdown row needs at least one leg with two or more points."; return false; }
    c.rows.push_back(row);
  }
  for (JsonVariant h : doc["hidden_before"].as<JsonArray>()) c.hiddenBefore.push_back(h.as<uint16_t>());
  if (NUM_LAMPS + (int)c.hiddenBefore.size() > MAX_LEDS) { error = "Too many hidden pixels."; return false; }

  cfg = c;
  for (int lamp = 0; lamp < NUM_LAMPS; lamp++) {
    int shift = 0;
    for (uint16_t h : cfg.hiddenBefore) if (h <= lamp) shift++;
    physical[lamp] = lamp + shift;
  }
  tracker.clear();
  for (int s = 0; s < NUM_SLOTS; s++) { buses[s].clear(); detour[s] = false; failCount[s] = 0; }
  tick = 0;
  return true;
}

static String readConfigFile() {
  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f) return String(DEFAULT_CONFIG);
  String s = f.readString(); f.close();
  return s.length() ? s : String(DEFAULT_CONFIG);
}

// ---------- SEPTA ----------

static double number(JsonVariant v) {            // SEPTA sends some numbers as text
  return v.is<const char*>() ? atof(v.as<const char*>()) : v.as<double>();
}

static bool httpGet(const String& url, String& body) {
  WiFiClientSecure client;
  client.setInsecure();                          // public read-only data; no certificate pinning
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) { lastError = "could not connect"; return false; }
  int code = http.GET();
  if (code != 200) { lastError = "HTTP " + String(code); http.end(); return false; }
  body = http.getString();
  http.end();
  return true;
}

static int slotOf(const std::string& route) {
  for (int s = 0; s < NUM_SLOTS; s++) if (route == cfg.routeId[s].c_str()) return s;
  return -1;
}

static bool fetchBuses(int slot) {
  String body;
  if (!httpGet("https://www3.septa.org/api/TransitView/index.php?route=" + cfg.routeId[slot], body)) return false;
  JsonDocument filter;
  JsonObject f = filter["bus"][0].to<JsonObject>();
  f["lat"] = true; f["lng"] = true; f["VehicleID"] = true; f["label"] = true; f["Direction"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) { lastError = "could not read bus data"; return false; }
  std::string route = cfg.routeId[slot].c_str();
  std::vector<board::Vehicle> list;
  for (JsonObject b : doc["bus"].as<JsonArray>()) {
    double lat = number(b["lat"]), lon = number(b["lng"]);
    if (lat == 0 || lon == 0) continue;
    board::Vehicle v;
    const char* id = b["VehicleID"] | (b["label"] | "");
    v.id = route + ":" + id;
    v.slot = slot;
    v.dir = board::dirLetter(b["Direction"] | "");
    v.pos = board::busToGrid(lon, lat, route, v.dir, cfg.zones);
    v.lon = lon; v.lat = lat;
    list.push_back(v);
  }
  buses[slot] = list;
  tracker.update(slot, list, millis());
  return true;
}

static void fetchDetour(int slot) {
  String body;
  if (!httpGet("https://www3.septa.org/api/BusDetours/index.php?route=" + cfg.routeId[slot], body)) return;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  bool any = false;
  for (JsonObject r : doc.as<JsonArray>())
    for (JsonObject d : r["route_info"].as<JsonArray>()) {      // count only reroutes that touch streets on the board
      if (board::isStopNotice(d["current_message"] | "")) continue;
      if (board::locationOnBoard(d["start_location"] | "") || board::locationOnBoard(d["end_location"] | "")) any = true;
    }
  detour[slot] = any;
}

// ---------- lamps ----------

static CRGB crgb(board::Color c) { return CRGB(c.r, c.g, c.b); }
static void setLamp(uint16_t lamp, board::Color c) { leds[physical[lamp]] = crgb(c); }

static void render() {
  uint32_t now = millis();
  fill_solid(leds, MAX_LEDS, CRGB::Black);

  if (now < testUntilMs) {                       // wiring check: every lamp dim, one bright lamp running down the chain
    for (int i = 0; i < NUM_LAMPS; i++) setLamp(i, {12, 12, 12});
    setLamp((now / 200) % NUM_LAMPS, {255, 255, 255});
    FastLED.show();
    return;
  }

  bool stale = !everOk || now - lastOkMs > 120000u;
  if (stale) {                                   // no live data: show no buses, pulse the home lamp
    uint8_t level = 40 + (sin8(now / 12) >> 2);
    setLamp(board::STREET_LAMPS[board::HOME_STREET_INDEX].led, board::scale(AMBER, level));
  } else {
    board::Color street[NUM_STREET];
    tracker.render(cfg.color, 255, cfg.tailLevel, now, street);
    for (int i = 0; i < NUM_STREET; i++) setLamp(board::STREET_LAMPS[i].led, street[i]);
    for (size_t r = 0; r < cfg.rows.size(); r++) {
      int slot = slotOf(cfg.rows[r].route);
      if (slot < 0) continue;
      int step = board::countdownStep(board::minutesToStop(cfg.rows[r], buses[slot]));
      if (step >= 0) setLamp(board::COUNT_LED[r][step], AMBER);
    }
  }
  for (int s = 0; s < NUM_SLOTS; s++) {
    if (!cfg.routeId[s].length()) continue;
    setLamp(board::KEY_LED[s], board::scale(cfg.color[s], 110));
    if (detour[s] && !stale) setLamp(board::DETOUR_LED[s], AMBER);
  }
  FastLED.show();
}

// ---------- settings page ----------

static String htmlEscape(const String& s) {
  String o; o.reserve(s.length() + 64);
  for (char ch : s) {
    if (ch == '&') o += "&amp;"; else if (ch == '<') o += "&lt;"; else if (ch == '>') o += "&gt;"; else o += ch;
  }
  return o;
}

static void handleRoot() {
  String h = F("<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'><title>Bus board</title>"
               "<style>body{font:16px system-ui;margin:24px;max-width:760px}textarea{width:100%;height:420px;font:13px monospace}"
               "td{padding:2px 14px 2px 0}button{font:16px system-ui;padding:8px 16px}</style><h1>Bus board</h1><table>");
  uint32_t now = millis();
  h += "<tr><td>Live data</td><td>" + (everOk ? String((now - lastOkMs) / 1000) + " s ago" : String("none yet")) + "</td></tr>";
  h += "<tr><td>Buses on the board</td><td>" + String(tracker.count()) + "</td></tr>";
  for (int s = 0; s < NUM_SLOTS; s++)
    if (cfg.routeId[s].length())
      h += "<tr><td>Route " + htmlEscape(cfg.routeId[s]) + "</td><td>" + String(buses[s].size()) + " in service" + (detour[s] ? ", detour reported" : "") + "</td></tr>";
  if (lastError.length()) h += "<tr><td>Last problem</td><td>" + htmlEscape(lastError) + "</td></tr>";
  h += F("</table><p><a href='/test'>Run the lamp wiring check (2 minutes)</a></p><h2>Settings</h2>"
         "<form method=post action=/save><textarea name=config>");
  h += htmlEscape(readConfigFile());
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
  FastLED.addLeds<WS2811, LED_PIN, LED_ORDER>(leds, MAX_LEDS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, 4000);
  LittleFS.begin(true);
  String error;
  if (!applyConfig(readConfigFile(), error)) applyConfig(String(DEFAULT_CONFIG), error);
  FastLED.setBrightness(cfg.brightness);
  setLamp(board::STREET_LAMPS[board::HOME_STREET_INDEX].led, {0, 0, 120});   // blue home lamp: waiting for Wi-Fi
  FastLED.show();

  WiFiManager wm;                                // first run: join the "BusBoard-Setup" network to enter Wi-Fi details
  wm.autoConnect("BusBoard-Setup");
  MDNS.begin("busboard");                        // settings page at http://busboard.local

  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/defaults", HTTP_POST, handleDefaults);
  server.on("/test", HTTP_GET, []() { testUntilMs = millis() + 120000u; server.sendHeader("Location", "/"); server.send(303); });
  server.begin();
}

void loop() {
  server.handleClient();
  uint32_t now = millis();

  // One route per tick, so all routes refresh once every fetch_seconds.
  if (WiFi.status() == WL_CONNECTED && (tick == 0 || now - lastTickMs >= cfg.fetchSeconds * 1000u / NUM_SLOTS)) {
    lastTickMs = now;
    int slot = tick % NUM_SLOTS;
    if (cfg.routeId[slot].length()) {
      if (fetchBuses(slot)) { everOk = true; lastOkMs = millis(); failCount[slot] = 0; }
      else if (++failCount[slot] > 6) buses[slot].clear();
      if (tick % (NUM_SLOTS * 25) < (uint32_t)NUM_SLOTS) fetchDetour(slot);       // detours: at start, then about every 10 minutes
    }
    tick++;
  }

  if (now - lastRenderMs >= 200) {
    lastRenderMs = now;
    FastLED.setBrightness(cfg.brightness);
    render();
  }
}
