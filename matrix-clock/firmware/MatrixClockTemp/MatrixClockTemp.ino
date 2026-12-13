// MatrixClockTemp.ino
// XIAO ESP32-C6 + Seeed LED Driver Board
//  - 8x MAX7219 8x8 modules (2 rows of 4): time + outside temperature
//  - 8x8 WS2812 (64 LED) panel: weather icon (sun, moon, clouds, rain, snow, storm, fog)
// Weather from Open-Meteo (no API key).
//
// Wiring
//   MAX7219 chain, from the board's 10-pin header:
//     5V -> VCC   GND -> GND   D10 -> DIN   D8 -> CLK   D7 -> CS
//   WS2812 8x8 panel, from the 4-pin screw terminal:
//     5V -> 5V    GND -> GND   A0 -> DIN
//   (Terminal 5V and the A0 level shifter run off the board's buck, so the
//    12V input must be plugged in for the RGB panel. USB alone won't light it.)
//
// Wi-Fi setup (no Wi-Fi details in the code):
//   On first boot, or if the saved network can't be reached, the clock shows
//   "SETUP / WiFi" and opens its own hotspot named MatrixClock-Setup.
//   Join it from a phone; the setup page should pop up by itself (if not, browse
//   to http://192.168.4.1). Pick your network, enter the password, Save.
//   The clock stores it and restarts. If it saved a network but can't reach it,
//   the hotspot stays up for 3 minutes, then the clock restarts and tries again.
//   To forget the saved network: hold the case button (D1 to GND), or the XIAO's
//   B (BOOT) button, for 5 seconds while the clock is running.
//
// Case button: a plain momentary push button between header pin D1 and GND
//   (both on the Seeed board's 10-pin header). No resistor needed; the sketch
//   turns on the ESP32's internal pull-up.
//
// Libraries (Arduino Library Manager): MD_Parola, MD_MAX72XX, Adafruit NeoPixel
// Board: esp32 by Espressif (built and tested on core 4.0.0) -> "XIAO_ESP32C6"

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <time.h>
#include <SPI.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <Adafruit_NeoPixel.h>

// ---------------- user settings ----------------
const char *SETUP_AP_NAME = "MatrixClock-Setup";   // open hotspot used only for setup
const uint32_t SETUP_TIMEOUT_MS = 3UL * 60UL * 1000UL; // portal timeout when a network is already saved
#define RESET_BTN D1        // case button: D1 (GPIO1) to GND, reads LOW when pressed
#define BOOT_BTN 9          // XIAO ESP32-C6 BOOT button is GPIO9 (Seeed wiki); reads LOW when pressed

// Rushville, IN. Change for another location.
const float LATITUDE  = 39.609;
const float LONGITUDE = -85.446;

// US Eastern with DST
const char *TZ_INFO = "EST5EDT,M3.2.0,M11.1.0";

const bool     USE_12_HOUR      = true;
// Brightness presets. A quick press of the case button steps to the next one;
// the choice is saved and survives power cycles.
//   MATRIX: MAX7219 0..15 (above ~8 with many dots lit, feed the matrices from the
//           screw-terminal 5V; the header 5V is behind a 1 A diode)
//   ICON:   WS2812 0..255
const uint8_t  MATRIX_LEVELS[]  = { 0, 2, 5, 9 };
const uint8_t  ICON_LEVELS[]    = { 6, 20, 45, 80 };
const uint8_t  NUM_LEVELS       = sizeof(MATRIX_LEVELS);
const uint8_t  DEFAULT_LEVEL    = 1;
uint8_t brightLevel = DEFAULT_LEVEL;
const uint32_t WEATHER_EVERY_MS = 10UL * 60UL * 1000UL;  // 10 min

// MAX7219 module type. If letters are rotated/mirrored try FC16_HW, PAROLA_HW, ICSTATION_HW.
// MatrixTest showed ICSTATION_HW draws each module upright, with module 0 at
// the front-left (data enters from the left). Parola expects module 0 on the
// right, so each row is mirrored left-to-right (PA_FLIP_LR) and the module type
// is ICSTATION_HW with its column order reversed (DR1CR0RR1_HW) to cancel the
// mirror inside each module.
// If text comes out mirrored: set REVERSE_MODULE_ORDER 0 and HARDWARE_TYPE ICSTATION_HW.
#define REVERSE_MODULE_ORDER 1
#if REVERSE_MODULE_ORDER
#define HARDWARE_TYPE MD_MAX72XX::DR1CR0RR1_HW
#else
#define HARDWARE_TYPE MD_MAX72XX::ICSTATION_HW
#endif
#define MAX_DEVICES   8
#define CS_PIN        D7
#define DATA_PIN      D10
#define CLK_PIN       D8
// Software (bit-banged) SPI: slower than the 8 MHz hardware SPI but much more
// tolerant of 3.3 V logic into the MAX7219s and long jumper wires.

#define ZONE_TIME 0           // swap with ZONE_TEMP if rows come out reversed
#define ZONE_TEMP 1
#define FLIP_SECOND_ROW 0     // 1 if the second MAX7219 row is upside down

// WS2812 panel
#define ICON_PIN     A0       // screw-terminal A0 (goes through the board's 3.3->5V shifter)
#define ICON_LEDS    64
#define SERPENTINE   0        // 1 if every other row of the panel runs backwards (zigzag)
// Cloud colour. The inside of the icon box is red plastic, which tints light
// bouncing around in it, so grey can come out pink. Lower CLOUD_R to cancel it.
#define CLOUD_R      90
#define CLOUD_G      150
#define CLOUD_B      170
#define ICON_ROTATE  1        // quarter turns counter-clockwise (0-3). 1 = rotate 90 deg left
#define ICON_MIRROR  0        // 1 if the icons come out mirrored after rotating
// ------------------------------------------------

MD_Parola P = MD_Parola(HARDWARE_TYPE, DATA_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);
Adafruit_NeoPixel icon(ICON_LEDS, ICON_PIN, NEO_GRB + NEO_KHZ800);

char szTime[8]  = "--:--";
char szTemp[10] = "...";

uint8_t degF[] = { 6, 3, 3, 124, 20, 20, 4 };   // degree-F glyph from the MD_Parola Zone_TimeMsg example

// ---------- 8x8 icons ----------
// Y=sun yellow  W=moon/snow white  G=cloud grey  B=rain blue  F=fog grey  .=off
const char *ICON_SUN[8] = {
  "Y..YY..Y",
  ".Y....Y.",
  "..YYYY..",
  "Y.YYYY.Y",
  "Y.YYYY.Y",
  "..YYYY..",
  ".Y....Y.",
  "Y..YY..Y" };
const char *ICON_MOON[8] = {
  "...WWW..",
  "..WW....",
  ".WW.....",
  ".WW.....",
  ".WW.....",
  ".WW.....",
  "..WW....",
  "...WWW.." };
const char *ICON_PARTLY_DAY[8] = {
  "Y.Y.....",
  ".YYY....",
  "YYYYY...",
  ".YYGG...",
  "Y.GGGGG.",
  ".GGGGGGG",
  "GGGGGGGG",
  ".GGGGGG." };
const char *ICON_PARTLY_NIGHT[8] = {
  "..WW....",
  ".W......",
  "W.......",
  "W..GG...",
  "W.GGGGG.",
  ".GGGGGGG",
  "GGGGGGGG",
  ".GGGGGG." };
const char *ICON_CLOUD[8] = {
  "........",
  "........",
  "...GG...",
  "..GGGGG.",
  ".GGGGGGG",
  "GGGGGGGG",
  ".GGGGGG.",
  "........" };
const char *ICON_RAIN[8] = {
  "...GG...",
  "..GGGGG.",
  ".GGGGGGG",
  "GGGGGGGG",
  ".GGGGGG.",
  "........",
  ".B..B..B",
  "B..B..B." };
const char *ICON_SNOW[8] = {
  "...GG...",
  "..GGGGG.",
  ".GGGGGGG",
  "GGGGGGGG",
  ".GGGGGG.",
  "........",
  "W.W.W.W.",
  ".W.W.W.W" };
const char *ICON_STORM[8] = {
  "...GG...",
  "..GGGGG.",
  ".GGGGGGG",
  "GGGGGGGG",
  ".GGYGGG.",
  "..YY....",
  "...YY...",
  "...Y...." };
const char *ICON_FOG[8] = {
  "........",
  "FFFFFF..",
  "........",
  "..FFFFFF",
  "........",
  "FFFFFF..",
  "........",
  "..FFFFFF" };

uint32_t colorFor(char c) {
  switch (c) {
    case 'Y': return Adafruit_NeoPixel::Color(255, 170, 0);
    case 'W': return Adafruit_NeoPixel::Color(200, 200, 255);
    case 'G': return Adafruit_NeoPixel::Color(CLOUD_R, CLOUD_G, CLOUD_B);
    case 'B': return Adafruit_NeoPixel::Color(0, 70, 255);
    case 'F': return Adafruit_NeoPixel::Color(90, 90, 90);
    default:  return 0;
  }
}

uint16_t xyToIndex(uint8_t x, uint8_t y) {
#if ICON_MIRROR
  x = 7 - x;
#endif
  for (uint8_t i = 0; i < (ICON_ROTATE & 3); i++) {   // each pass turns the image 90 deg left
    uint8_t nx = y, ny = 7 - x;
    x = nx; y = ny;
  }
#if SERPENTINE
  if (y & 1) x = 7 - x;
#endif
  return y * 8 + x;
}

const char *const *lastIcon = nullptr;

void drawIcon(const char *const *rows) {
  lastIcon = rows;
  icon.clear();
  for (uint8_t y = 0; y < 8; y++)
    for (uint8_t x = 0; x < 8; x++)
      icon.setPixelColor(xyToIndex(x, y), colorFor(rows[y][x]));
  icon.show();
}

// WMO weather codes as documented by Open-Meteo
const char *const *iconForCode(int code, bool isDay) {
  if (code == 0)                         return isDay ? ICON_SUN : ICON_MOON;
  if (code == 1 || code == 2)            return isDay ? ICON_PARTLY_DAY : ICON_PARTLY_NIGHT;
  if (code == 3)                         return ICON_CLOUD;
  if (code == 45 || code == 48)          return ICON_FOG;
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return ICON_RAIN;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86)   return ICON_SNOW;
  if (code >= 95)                        return ICON_STORM;
  return ICON_CLOUD;
}

// ---------- network ----------
Preferences prefs;
WebServer server(80);
DNSServer dns;
bool portalMode = false;
uint32_t portalStartedMs = 0;
String savedSsid, savedPass;

void loadCreds() {
  prefs.begin("wifi", true);
  savedSsid = prefs.getString("ssid", "");
  savedPass = prefs.getString("pass", "");
  prefs.end();
}

void saveCreds(const String &ssid, const String &pass) {
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
}

void clearCreds() {
  prefs.begin("wifi", false);
  prefs.clear();
  prefs.end();
}

bool connectWiFi(uint32_t timeoutMs) {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (savedSsid.length() == 0) return false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    P.displayAnimate();
    delay(100);
  }
  return WiFi.status() == WL_CONNECTED;
}

String htmlEscape(const String &in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

void handleRoot() {
  int n = WiFi.scanNetworks();
  String page =
    "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Matrix Clock setup</title><style>body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:0 12px}"
    "input,select,button{width:100%;padding:10px;margin:6px 0 14px;font-size:16px;box-sizing:border-box}</style></head><body>"
    "<h2>Matrix Clock Wi-Fi</h2><form method='POST' action='/save'>"
    "<label>Network</label><input name='ssid' list='nets' required autocomplete='off'><datalist id='nets'>";
  for (int i = 0; i < n; i++) page += "<option value=\"" + htmlEscape(WiFi.SSID(i)) + "\">";
  page += "</datalist><label>Password</label><input name='pass' type='password'>"
          "<button type='submit'>Save</button></form>";
  if (n <= 0) page += "<p>No networks found; type the name in.</p>";
  page += "</body></html>";
  WiFi.scanDelete();
  server.send(200, "text/html", page);
}

void handleSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();
  if (ssid.length() == 0) { server.send(400, "text/plain", "Network name is required"); return; }
  saveCreds(ssid, pass);
  server.send(200, "text/html",
              "<!DOCTYPE html><html><body style='font-family:sans-serif'><h2>Saved</h2>"
              "<p>The clock is restarting and will join your network.</p></body></html>");
  delay(1500);
  ESP.restart();
}

void handleRedirect() {     // captive portal: send every other URL to the setup page
  server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
  server.send(302, "text/plain", "");
}

void startPortal() {
  portalMode = true;
  portalStartedMs = millis();
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);                // STA half is needed for the network scan
  WiFi.softAP(SETUP_AP_NAME);
  delay(200);
  dns.start(53, "*", WiFi.softAPIP());
  server.on("/", handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.onNotFound(handleRedirect);
  server.begin();
  strcpy(szTime, "SETUP");
  strcpy(szTemp, "WiFi");
  P.displayReset(ZONE_TIME);
  P.displayReset(ZONE_TEMP);
  Serial.printf("Setup hotspot '%s' up at %s\n", SETUP_AP_NAME, WiFi.softAPIP().toString().c_str());
}

uint32_t msgUntil = 0;       // while set, the top row shows a message instead of the time

void loadBrightness() {
  prefs.begin("disp", true);
  brightLevel = prefs.getUChar("bright", DEFAULT_LEVEL);
  prefs.end();
  if (brightLevel >= NUM_LEVELS) brightLevel = DEFAULT_LEVEL;
}

void applyBrightness() {
  P.setIntensity(MATRIX_LEVELS[brightLevel]);
  icon.setBrightness(ICON_LEVELS[brightLevel]);
  if (lastIcon) drawIcon(lastIcon);    // NeoPixel brightness scaling is lossy, so redraw
}

void nextBrightness() {
  brightLevel = (brightLevel + 1) % NUM_LEVELS;
  prefs.begin("disp", false);
  prefs.putUChar("bright", brightLevel);
  prefs.end();
  applyBrightness();
  if (!portalMode) {                    // show "BRT n" on the top row for 1.5 s
    snprintf(szTime, sizeof(szTime), "BRT%u", brightLevel + 1);
    P.displayReset(ZONE_TIME);
    msgUntil = millis() + 1500;
  }
  Serial.printf("Brightness level %u: matrix %u, icon %u\n", brightLevel + 1,
                MATRIX_LEVELS[brightLevel], ICON_LEVELS[brightLevel]);
}

// Case button (or the XIAO's BOOT button):
//   quick press (< 1 s)  -> next brightness level
//   hold 5 s             -> forget Wi-Fi and restart into setup
void handleButton() {
  static bool lastRaw = false, stable = false;
  static uint32_t lastChange = 0, downSince = 0;
  bool raw = (digitalRead(RESET_BTN) == LOW || digitalRead(BOOT_BTN) == LOW);
  if (raw != lastRaw) { lastRaw = raw; lastChange = millis(); }
  if (millis() - lastChange < 30) return;          // 30 ms debounce
  if (raw != stable) {
    stable = raw;
    if (stable) {
      downSince = millis();
    } else {
      uint32_t held = millis() - downSince;
      if (held < 1000) nextBrightness();
    }
  }
  if (stable && millis() - downSince > 5000) {
    Serial.println("Button held: clearing Wi-Fi settings");
    clearCreds();
    delay(200);
    ESP.restart();
  }
}

// Find a numeric field inside the "current":{...} object
bool readCurrentField(const String &body, const char *name, float &out) {
  int cur = body.indexOf("\"current\":{");
  if (cur < 0) return false;
  String key = String("\"") + name + "\":";
  int k = body.indexOf(key, cur);
  if (k < 0) return false;
  out = body.substring(k + key.length()).toFloat();
  return true;
}

bool fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) return false;

  char url[220];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
           "&current=temperature_2m,weather_code,is_day&temperature_unit=fahrenheit",
           LATITUDE, LONGITUDE);

  WiFiClientSecure client;
  client.setInsecure();               // public weather data, no cert pinning
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("Weather request failed: HTTP %d (%s)\n", code, http.errorToString(code).c_str());
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();

  // e.g. "current":{"time":"...","interval":900,"temperature_2m":39.2,"weather_code":0,"is_day":0}
  float t, wc, day;
  if (!readCurrentField(body, "temperature_2m", t)) {
    Serial.println("Weather reply had no temperature_2m field");
    return false;
  }
  snprintf(szTemp, sizeof(szTemp), "%d$", (int)lroundf(t));

  if (readCurrentField(body, "weather_code", wc) && readCurrentField(body, "is_day", day)) {
    drawIcon(iconForCode((int)wc, day > 0.5f));
    Serial.printf("temp %.1fF  code %d  day %d\n", t, (int)wc, (int)day);
  }
  return true;
}

void updateTime(bool colon) {
  struct tm ti;
  if (!getLocalTime(&ti, 10)) { strcpy(szTime, "--:--"); return; }
  int h = ti.tm_hour;
  if (USE_12_HOUR) { h %= 12; if (h == 0) h = 12; }
  snprintf(szTime, sizeof(szTime), USE_12_HOUR ? "%d%c%02d" : "%02d%c%02d",
           h, colon ? ':' : ' ', ti.tm_min);
}

void setup() {
  Serial.begin(115200);

  icon.begin();
  icon.setBrightness(ICON_LEVELS[DEFAULT_LEVEL]);
  icon.clear();
  icon.show();

  // Power-on self-test for the 64-LED panel: red, green, blue, then off.
  // If this doesn't light, it's power or wiring (12V input, 5V/GND/A0 to DIN),
  // not the weather code.
  const uint32_t testColors[] = { Adafruit_NeoPixel::Color(255, 0, 0), Adafruit_NeoPixel::Color(0, 255, 0),
                                  Adafruit_NeoPixel::Color(0, 0, 255) };
  icon.setBrightness(60);           // brighter than normal so the test is easy to see
  for (uint32_t c : testColors) {
    icon.fill(c);
    icon.show();
    delay(700);
  }
  icon.clear();
  icon.show();
  Serial.println("RGB panel self-test done");

  P.begin(2);
  P.setZone(0, 0, 3);
  P.setZone(1, 4, 7);
#if REVERSE_MODULE_ORDER
  P.setZoneEffect(0, true, PA_FLIP_LR);
  P.setZoneEffect(1, true, PA_FLIP_LR);
#endif
#if FLIP_SECOND_ROW
  P.setZoneEffect(1, true, PA_FLIP_UD);
  P.setZoneEffect(1, !REVERSE_MODULE_ORDER, PA_FLIP_LR);
#endif
  loadBrightness();
  applyBrightness();
  P.addChar('$', degF);
  P.displayZoneText(ZONE_TIME, szTime, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  P.displayZoneText(ZONE_TEMP, szTemp, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  P.displayAnimate();

  pinMode(RESET_BTN, INPUT_PULLUP);
  pinMode(BOOT_BTN, INPUT_PULLUP);
  loadCreds();
  if (!connectWiFi(20000)) {
    startPortal();
    return;
  }
  Serial.printf("Connected to %s, IP %s\n", savedSsid.c_str(), WiFi.localIP().toString().c_str());
  configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov");
  if (fetchWeather()) P.displayReset(ZONE_TEMP);
}

void loop() {
  static uint32_t lastSec = 0, lastWx = 0;
  static bool colon = true;

  P.displayAnimate();
  handleButton();

  if (portalMode) {
    server.handleClient();
    if (savedSsid.length() && millis() - portalStartedMs > SETUP_TIMEOUT_MS) ESP.restart();
    return;
  }

  if (millis() - lastSec >= 1000) {
    lastSec = millis();
    if (millis() < msgUntil) return;
    updateTime(colon);
    colon = !colon;
    P.displayReset(ZONE_TIME);
  }

  if (millis() - lastWx >= WEATHER_EVERY_MS) {
    lastWx = millis();
    connectWiFi(10000);
    if (fetchWeather()) P.displayReset(ZONE_TEMP);
  }
}
