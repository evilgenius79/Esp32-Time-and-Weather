/*
  KnobWeather - weather clock for the Elecrow CrowPanel 1.28" HMI ESP32 Rotary Display
  (ESP32-S3R8, GC9A01 240x240 round IPS, rotary knob + press, 5 WS2812 ambient LEDs)

  Turn the knob:  Now  ->  Next 12 hours  ->  Tomorrow  ->  next 5 days
  Press:          next brightness level (screen + LEDs)
  Double-press:   switch F / C
  Hold 5 s:       forget Wi-Fi and restart into the setup hotspot
  No input 45 s:  returns to the Now page

  First boot (or after the 5 s hold) it opens an open hotspot "WeatherKnob-Setup".
  Join it with a phone, pick your network, type the password, Save. Credentials are
  stored in flash (Preferences), never in this file.

  Pin map and display setup are copied from Elecrow's factory firmware
  (RotaryScreen_1_28.ino / Lesson03-Rotate.ino in the official repo):
    GC9A01 SPI2: SCLK 10, MOSI 11, DC 3, CS 9, RST 14, 3-wire, 80 MHz, invert=true
    backlight PWM GPIO46, power rails GPIO1 + GPIO2 HIGH, GPIO40 LOW
    encoder A 45, B 42, push 41 (INPUT_PULLUP, LOW = pressed)
    WS2812 x5 on GPIO48, GRB

  Arduino IDE board settings (Tools menu), board "ESP32S3 Dev Module":
    USB CDC On Boot: Enabled          USB Mode: Hardware CDC and JTAG
    Flash Size: 16MB (128Mb)          PSRAM: OPI PSRAM
    Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
  Libraries: LovyanGFX, ArduinoJson (7.x), Adafruit NeoPixel
*/

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <Adafruit_NeoPixel.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <time.h>
#include "KnobTypes.h"     // enums live here so the IDE's auto-prototypes can see them

// ------------------------------------------------------------ settings
const char *SETUP_AP_NAME = "WeatherKnob-Setup";
const float LATITUDE  = 39.609;                    // Rushville, IN
const float LONGITUDE = -85.446;
const char *TZ_INFO   = "EST5EDT,M3.2.0,M11.1.0";  // US Eastern with DST
const bool  USE_12_HOUR = true;
#define SCREEN_ROTATION   0      // 0-3: quarter turns, to suit how it sits in the holder
#define KNOB_REVERSE      0      // 1 if clockwise goes the wrong way
const uint32_t WEATHER_EVERY_MS = 10UL * 60UL * 1000UL;
const uint32_t RETRY_EVERY_MS   = 60UL * 1000UL;
const uint32_t IDLE_HOME_MS     = 45UL * 1000UL;
const uint32_t SETUP_TIMEOUT_MS = 3UL * 60UL * 1000UL;   // only when a network is already saved

// brightness levels: backlight duty (0-255) and LED brightness (0-255)
const uint8_t BL_LEVELS[]  = { 25, 70, 130, 190, 255 };
const uint8_t LED_LEVELS[] = { 0, 10, 25, 50, 90 };
const uint8_t NUM_LEVELS = sizeof(BL_LEVELS);
const uint8_t DEFAULT_LEVEL = 2;

// ------------------------------------------------------------ pins (Elecrow factory firmware)
#define PIN_RAIL1      1
#define PIN_RAIL2      2
#define PIN_POWER_LED  40
#define PIN_BACKLIGHT  46
#define PIN_ENC_A      45
#define PIN_ENC_B      42
#define PIN_ENC_SW     41
#define PIN_LEDS       48
#define NUM_LEDS       5

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 _panel;
  lgfx::Bus_SPI _bus;
 public:
  LGFX(void) {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 80000000;
      cfg.freq_read = 20000000;
      cfg.spi_3wire = true;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = 10;
      cfg.pin_mosi = 11;
      cfg.pin_miso = -1;
      cfg.pin_dc = 3;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = 9;
      cfg.pin_rst = 14;
      cfg.pin_busy = -1;
      cfg.memory_width = 240;
      cfg.memory_height = 240;
      cfg.panel_width = 240;
      cfg.panel_height = 240;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits = 1;
      cfg.readable = false;
      cfg.invert = true;
      cfg.rgb_order = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

LGFX tft;
LGFX_Sprite cv(&tft);                 // full-screen canvas, drawn then pushed in one go
Adafruit_NeoPixel leds(NUM_LEDS, PIN_LEDS, NEO_GRB + NEO_KHZ800);
Preferences prefs;
WebServer server(80);
DNSServer dns;

// ------------------------------------------------------------ colours
uint16_t C_BG, C_TEXT, C_DIM, C_FAINT, C_SUN, C_MOON, C_CLOUD, C_DCLOUD, C_RAIN, C_SNOW, C_BOLT, C_HOT, C_COLD;
void initColors() {
  C_BG     = cv.color565(6, 10, 22);
  C_TEXT   = cv.color565(235, 240, 248);
  C_DIM    = cv.color565(140, 150, 170);
  C_FAINT  = cv.color565(55, 62, 80);
  C_SUN    = cv.color565(255, 196, 40);
  C_MOON   = cv.color565(220, 225, 240);
  C_CLOUD  = cv.color565(200, 210, 225);
  C_DCLOUD = cv.color565(120, 128, 150);
  C_RAIN   = cv.color565(70, 160, 255);
  C_SNOW   = cv.color565(240, 248, 255);
  C_BOLT   = cv.color565(255, 220, 60);
  C_HOT    = cv.color565(255, 140, 70);
  C_COLD   = cv.color565(110, 180, 255);
}

// ------------------------------------------------------------ weather data
struct Now   { float temp, feels; int hum; float wind; int code; bool day; };
struct Hour  { time_t t; float temp; int code; int pop; bool day; };
struct Day   { time_t t; int code; float hi, lo; int pop; time_t rise, set; };
Now  wNow;
Hour wHours[12];
Day  wDays[7];
int  nHours = 0, nDays = 0;
bool haveData = false;
uint32_t lastFetchOk = 0;

// ------------------------------------------------------------ state
const int NUM_PAGES = 8;             // 0 now, 1 hours, 2..7 days 1..6
int page = 0;
uint8_t brightLevel = DEFAULT_LEVEL;
bool useF = true;
bool portalMode = false;
uint32_t portalStartedMs = 0;
String savedSsid, savedPass;
uint32_t lastInputMs = 0;
uint32_t overlayUntil = 0;
enum Overlay { OV_NONE, OV_BRIGHT, OV_UNITS };
Overlay overlay = OV_NONE;
bool dirty = true;
uint32_t holdStartMs = 0;            // >0 while the knob is held down

// ------------------------------------------------------------ encoder (same decode as Elecrow's)
volatile int8_t encQuarter = 0;
volatile int32_t encDetents = 0;
volatile uint8_t encLast = 0;
portMUX_TYPE encMux = portMUX_INITIALIZER_UNLOCKED;
DRAM_ATTR static const int8_t ENC_TABLE[16] = { 0, -1, 1, 0,  1, 0, 0, -1,  -1, 0, 0, 1,  0, 1, -1, 0 };

void IRAM_ATTR encoderISR() {
  uint8_t s = ((uint8_t)digitalRead(PIN_ENC_A) << 1) | (uint8_t)digitalRead(PIN_ENC_B);
  int8_t m = ENC_TABLE[(encLast << 2) | s];
  portENTER_CRITICAL_ISR(&encMux);
  encLast = s;
  if (m) {
    encQuarter += m;
    if (encQuarter >= 4)       { encDetents++; encQuarter -= 4; }
    else if (encQuarter <= -4) { encDetents--; encQuarter += 4; }
  }
  portEXIT_CRITICAL_ISR(&encMux);
}

int32_t takeDetents() {
  portENTER_CRITICAL(&encMux);
  int32_t d = encDetents;
  encDetents = 0;
  portEXIT_CRITICAL(&encMux);
  return KNOB_REVERSE ? -d : d;
}

// ------------------------------------------------------------ helpers
float dispT(float f) { return useF ? f : (f - 32.0f) * 5.0f / 9.0f; }

IconKind iconFor(int code, bool day) {
  if (code <= 1)  return day ? IK_SUN : IK_MOON;
  if (code == 2)  return day ? IK_PARTLY_DAY : IK_PARTLY_NIGHT;
  if (code == 3)  return IK_CLOUD;
  if (code == 45 || code == 48) return IK_FOG;
  if (code >= 51 && code <= 55) return IK_DRIZZLE;
  if (code == 56 || code == 57 || code == 66 || code == 67) return IK_SLEET;
  if ((code >= 61 && code <= 65) || (code >= 80 && code <= 82)) return IK_RAIN;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return IK_SNOW;
  if (code >= 95) return IK_STORM;
  return IK_CLOUD;
}

const char *condText(int code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Cloudy";
    case 45: case 48: return "Fog";
    case 51: case 53: case 55: return "Drizzle";
    case 56: case 57: return "Freezing drizzle";
    case 61: return "Light rain";
    case 63: return "Rain";
    case 65: return "Heavy rain";
    case 66: case 67: return "Freezing rain";
    case 71: return "Light snow";
    case 73: return "Snow";
    case 75: return "Heavy snow";
    case 77: return "Snow grains";
    case 80: case 81: return "Showers";
    case 82: return "Heavy showers";
    case 85: case 86: return "Snow showers";
    case 95: return "Thunderstorms";
    case 96: case 99: return "Storms + hail";
  }
  return "--";
}

// temperature (always in F) -> colour, cold blue .. hot red
uint16_t tempColor(float f) {
  struct Stop { float f; uint8_t r, g, b; };
  static const Stop st[] = { {10, 120, 120, 255}, {32, 90, 190, 255}, {50, 90, 220, 170},
                             {65, 200, 230, 90}, {78, 255, 190, 60}, {90, 255, 110, 60}, {100, 255, 60, 70} };
  const int n = sizeof(st) / sizeof(st[0]);
  if (f <= st[0].f) return cv.color565(st[0].r, st[0].g, st[0].b);
  for (int i = 1; i < n; i++) {
    if (f <= st[i].f) {
      float k = (f - st[i - 1].f) / (st[i].f - st[i - 1].f);
      return cv.color565(st[i - 1].r + k * (st[i].r - st[i - 1].r),
                         st[i - 1].g + k * (st[i].g - st[i - 1].g),
                         st[i - 1].b + k * (st[i].b - st[i - 1].b));
    }
  }
  return cv.color565(st[n - 1].r, st[n - 1].g, st[n - 1].b);
}

bool timeValid() { return time(nullptr) > 1700000000; }

void fmtClock(time_t t, char *out, size_t n, bool ampm) {
  struct tm tmv;
  localtime_r(&t, &tmv);
  if (USE_12_HOUR) {
    int h = tmv.tm_hour % 12; if (h == 0) h = 12;
    if (ampm) snprintf(out, n, "%d:%02d%c", h, tmv.tm_min, tmv.tm_hour < 12 ? 'a' : 'p');
    else      snprintf(out, n, "%d:%02d", h, tmv.tm_min);
  } else {
    snprintf(out, n, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
  }
}

// draws a number with a hand-drawn degree ring (the smooth fonts are ASCII only)
void drawTemp(int cx, int cy, float f, const lgfx::IFont *font, uint16_t col, float ringScale = 1.0f) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%d", (int)lroundf(dispT(f)));
  cv.setFont(font);
  cv.setTextColor(col);
  int w = cv.textWidth(buf), h = cv.fontHeight();
  int r = max(2, (int)(h * 0.09f * ringScale));
  int total = w + r * 2 + 3;
  int x0 = cx - total / 2;
  cv.setTextDatum(middle_left);
  cv.drawString(buf, x0, cy);
  int rx = x0 + w + r + 2, ry = cy - h / 2 + r + (int)(h * 0.12f);
  cv.fillSmoothCircle(rx, ry, r, col);
  cv.fillSmoothCircle(rx, ry, max(1, r - max(1, r / 2)), C_BG);
}

void centerText(const char *s, int y, const lgfx::IFont *font, uint16_t col) {
  cv.setFont(font);
  cv.setTextColor(col);
  cv.setTextDatum(middle_center);
  cv.drawString(s, 120, y);
}

// ------------------------------------------------------------ icons (vector, scale s = half-size)
void cloudShape(int cx, int cy, float s, uint16_t col) {
  cv.fillSmoothCircle(cx - 0.42f * s, cy + 0.10f * s, 0.30f * s, col);
  cv.fillSmoothCircle(cx - 0.02f * s, cy - 0.12f * s, 0.42f * s, col);
  cv.fillSmoothCircle(cx + 0.42f * s, cy + 0.08f * s, 0.32f * s, col);
  cv.fillSmoothRoundRect(cx - 0.72f * s, cy + 0.02f * s, 1.46f * s, 0.40f * s, 0.20f * s, col);
}

void sunShape(int cx, int cy, float s) {
  for (int i = 0; i < 8; i++) {
    float a = i * PI / 4;
    cv.drawWideLine(cx + cosf(a) * 0.62f * s, cy + sinf(a) * 0.62f * s,
                    cx + cosf(a) * 0.90f * s, cy + sinf(a) * 0.90f * s, max(1.0f, 0.06f * s), C_SUN);
  }
  cv.fillSmoothCircle(cx, cy, 0.45f * s, C_SUN);
}

void moonShape(int cx, int cy, float s) {
  cv.fillSmoothCircle(cx, cy, 0.50f * s, C_MOON);
  cv.fillSmoothCircle(cx + 0.26f * s, cy - 0.20f * s, 0.44f * s, C_BG);
}

void drawIcon(int cx, int cy, float s, IconKind k) {
  switch (k) {
    case IK_SUN:  sunShape(cx, cy, s); break;
    case IK_MOON: moonShape(cx, cy, s); break;
    case IK_PARTLY_DAY:
      sunShape(cx - 0.30f * s, cy - 0.28f * s, 0.70f * s);
      cloudShape(cx + 0.12f * s, cy + 0.18f * s, 0.80f * s, C_CLOUD);
      break;
    case IK_PARTLY_NIGHT:
      moonShape(cx - 0.28f * s, cy - 0.28f * s, 0.80f * s);
      cloudShape(cx + 0.12f * s, cy + 0.18f * s, 0.80f * s, C_CLOUD);
      break;
    case IK_CLOUD:
      cloudShape(cx + 0.25f * s, cy - 0.15f * s, 0.60f * s, C_DCLOUD);
      cloudShape(cx - 0.05f * s, cy + 0.10f * s, 0.85f * s, C_CLOUD);
      break;
    case IK_FOG:
      cloudShape(cx, cy - 0.30f * s, 0.75f * s, C_DCLOUD);
      for (int i = 0; i < 3; i++) {
        float y = cy + (0.25f + i * 0.22f) * s;
        float off = (i % 2) ? 0.12f * s : 0;
        cv.drawWideLine(cx - 0.75f * s + off, y, cx + 0.75f * s - off, y, max(1.0f, 0.05f * s), C_DIM);
      }
      break;
    case IK_DRIZZLE: case IK_RAIN: case IK_SLEET: case IK_SNOW: case IK_STORM: {
      cloudShape(cx, cy - 0.28f * s, 0.85f * s, k == IK_STORM ? C_DCLOUD : C_CLOUD);
      float y0 = cy + 0.30f * s;
      if (k == IK_STORM) {
        float bx = cx + 0.05f * s, by = cy + 0.10f * s;
        cv.fillTriangle(bx, by, bx - 0.30f * s, by + 0.42f * s, bx - 0.02f * s, by + 0.42f * s, C_BOLT);
        cv.fillTriangle(bx - 0.10f * s, by + 0.36f * s, bx + 0.20f * s, by + 0.36f * s, bx - 0.20f * s, by + 0.85f * s, C_BOLT);
      } else {
        for (int i = 0; i < 3; i++) {
          float x = cx + (i - 1) * 0.38f * s;
          float yy = y0 + ((i % 2) ? 0.12f * s : 0);
          bool flake = (k == IK_SNOW) || (k == IK_SLEET && i == 1);
          if (flake) {
            float r = 0.17f * s;
            for (int j = 0; j < 3; j++) {
              float a = j * PI / 3;
              cv.drawWideLine(x - cosf(a) * r, yy + 0.2f * s - sinf(a) * r, x + cosf(a) * r, yy + 0.2f * s + sinf(a) * r,
                              max(0.9f, 0.045f * s), C_SNOW);
            }
          } else {
            float len = (k == IK_DRIZZLE) ? 0.22f * s : 0.38f * s;
            cv.drawWideLine(x, yy, x - 0.12f * s, yy + len, max(1.0f, 0.05f * s), C_RAIN);
          }
        }
      }
      break;
    }
  }
}

// ------------------------------------------------------------ page chrome
void drawPageDots() {
  const float spread = 7.0f;                     // degrees between dots
  float start = 90.0f + spread * (NUM_PAGES - 1) / 2.0f;
  for (int i = 0; i < NUM_PAGES; i++) {
    float a = (start - i * spread) * DEG_TO_RAD;
    int x = 120 + cosf(a) * 110, y = 120 + sinf(a) * 110;
    if (i == page) cv.fillSmoothCircle(x, y, 3, C_TEXT);
    else           cv.fillSmoothCircle(x, y, 2, C_FAINT);
  }
}

void drawTopClock(int y, const lgfx::IFont *font, uint16_t col) {
  char buf[12];
  if (timeValid()) fmtClock(time(nullptr), buf, sizeof(buf), false);
  else strcpy(buf, "--:--");
  centerText(buf, y, font, col);
}

void drawStaleMark() {
  if (!haveData || millis() - lastFetchOk > 40UL * 60UL * 1000UL) {
    cv.fillSmoothCircle(120, 10, 3, cv.color565(255, 80, 60));   // red dot = data old / missing
  }
}

// ------------------------------------------------------------ pages
void pageNow() {
  drawTopClock(36, &fonts::DejaVu24, C_TEXT);
  if (!haveData) { centerText("Getting weather...", 125, &fonts::DejaVu18, C_DIM); return; }
  drawIcon(74, 104, 36, iconFor(wNow.code, wNow.day));
  drawTemp(162, 104, wNow.temp, &fonts::DejaVu56, tempColor(wNow.temp));
  centerText(condText(wNow.code), 152, &fonts::DejaVu18, C_TEXT);

  // today's high / low
  if (nDays > 0) {
    cv.setFont(&fonts::DejaVu18);
    drawTemp(92, 178, wDays[0].hi, &fonts::DejaVu18, C_HOT);
    drawTemp(148, 178, wDays[0].lo, &fonts::DejaVu18, C_COLD);
    cv.setTextColor(C_DIM); cv.setTextDatum(middle_center);
    cv.drawString("H", 64, 178); cv.drawString("L", 120, 178);
  }
  char buf[40];
  snprintf(buf, sizeof(buf), "feels %d  %d%%  %d mph", (int)lroundf(dispT(wNow.feels)), wNow.hum, (int)lroundf(wNow.wind));
  centerText(buf, 202, &fonts::DejaVu12, C_DIM);
}

void pageHours() {
  if (!haveData || nHours == 0) { centerText("--", 125, &fonts::DejaVu24, C_DIM); return; }
  float lo = 999, hi = -999; int maxPop = 0, maxPopI = 0;
  for (int i = 0; i < nHours; i++) {
    lo = min(lo, wHours[i].temp); hi = max(hi, wHours[i].temp);
    if (wHours[i].pop > maxPop) { maxPop = wHours[i].pop; maxPopI = i; }
  }
  for (int i = 0; i < nHours; i++) {
    struct tm tmv; localtime_r(&wHours[i].t, &tmv);
    float a = ((tmv.tm_hour % 12) * 30.0f - 90.0f);
    float ar = a * DEG_TO_RAD;
    // precipitation chance as a rim segment (blue, stronger = likelier)
    if (wHours[i].pop >= 10) {
      uint8_t k = 60 + wHours[i].pop * 195 / 100;
      cv.fillArc(120, 120, 104, 114, a - 13, a + 13, cv.color565(k * 70 / 255, k * 160 / 255, k));
    }
    // temperature
    char buf[6];
    snprintf(buf, sizeof(buf), "%d", (int)lroundf(dispT(wHours[i].temp)));
    cv.setFont(&fonts::DejaVu18);
    cv.setTextDatum(middle_center);
    cv.setTextColor(tempColor(wHours[i].temp));
    cv.drawString(buf, 120 + cosf(ar) * 86, 120 + sinf(ar) * 86);
    // hour label
    int h = tmv.tm_hour % 12; if (h == 0) h = 12;
    if (USE_12_HOUR) snprintf(buf, sizeof(buf), "%d%c", h, tmv.tm_hour < 12 ? 'a' : 'p');
    else snprintf(buf, sizeof(buf), "%d", tmv.tm_hour);
    cv.setFont(&fonts::DejaVu9);
    cv.setTextColor(i == 0 ? C_TEXT : C_DIM);
    cv.drawString(buf, 120 + cosf(ar) * 62, 120 + sinf(ar) * 62);
    if (i == 0) cv.drawCircle(120 + cosf(ar) * 86, 120 + sinf(ar) * 86, 15, C_TEXT);   // "now"
  }
  // centre summary
  int ci = maxPop >= 30 ? maxPopI : 0;
  drawIcon(120, 106, 15, iconFor(wHours[ci].code, wHours[ci].day));
  char buf[24];
  snprintf(buf, sizeof(buf), "%d - %d", (int)lroundf(dispT(lo)), (int)lroundf(dispT(hi)));
  centerText(buf, 132, &fonts::DejaVu12, C_TEXT);
  centerText("next 12 h", 146, &fonts::DejaVu9, C_DIM);
  if (maxPop >= 10) { snprintf(buf, sizeof(buf), "precip %d%%", maxPop); centerText(buf, 159, &fonts::DejaVu9, C_RAIN); }
}

void pageDay(int d) {
  if (!haveData || d >= nDays) { centerText("--", 120, &fonts::DejaVu24, C_DIM); return; }
  const Day &D = wDays[d];
  struct tm tmv; localtime_r(&D.t, &tmv);
  static const char *WD[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  static const char *MO[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  centerText(d == 1 ? "Tomorrow" : WD[tmv.tm_wday], 40, &fonts::DejaVu24, C_TEXT);
  char buf[40];
  snprintf(buf, sizeof(buf), "%s %d", MO[tmv.tm_mon], tmv.tm_mday);
  centerText(buf, 64, &fonts::DejaVu12, C_DIM);
  drawIcon(120, 102, 30, iconFor(D.code, true));
  drawTemp(84, 150, D.hi, &fonts::DejaVu40, C_HOT);
  drawTemp(160, 150, D.lo, &fonts::DejaVu24, C_COLD);
  centerText(condText(D.code), 180, &fonts::DejaVu18, C_TEXT);
  char r[10], s[10];
  fmtClock(D.rise, r, sizeof(r), true);
  fmtClock(D.set, s, sizeof(s), true);
  snprintf(buf, sizeof(buf), "precip %d%%   sun %s-%s", D.pop, r, s);
  centerText(buf, 202, &fonts::DejaVu9, C_DIM);
}

void pagePortal() {
  centerText("Wi-Fi setup", 62, &fonts::DejaVu24, C_TEXT);
  centerText("join the hotspot", 98, &fonts::DejaVu12, C_DIM);
  centerText(SETUP_AP_NAME, 120, &fonts::DejaVu18, C_SUN);
  centerText("then open", 146, &fonts::DejaVu12, C_DIM);
  centerText(WiFi.softAPIP().toString().c_str(), 166, &fonts::DejaVu18, C_TEXT);
}

void drawOverlays() {
  if (millis() < overlayUntil) {
    cv.fillSmoothCircle(120, 120, 62, cv.color565(20, 26, 44));
    if (overlay == OV_BRIGHT) {
      // arc from lower-left over the top to lower-right (0 deg = 3 o'clock, clockwise)
      const float span = 240.0f / NUM_LEVELS;
      for (int i = 0; i < NUM_LEVELS; i++) {
        float a0 = 150.0f + i * span + 3, a1 = 150.0f + (i + 1) * span - 3;
        cv.fillArc(120, 120, 48, 56, a0, a1, i <= brightLevel ? C_SUN : C_FAINT);
      }
      centerText("brightness", 112, &fonts::DejaVu12, C_DIM);
      char b[4]; snprintf(b, sizeof(b), "%u", brightLevel + 1);
      centerText(b, 136, &fonts::DejaVu24, C_TEXT);
    } else if (overlay == OV_UNITS) {
      centerText("units", 106, &fonts::DejaVu12, C_DIM);
      {
        const char *u = useF ? "F" : "C";
        centerText(u, 134, &fonts::DejaVu40, C_TEXT);
        int w = cv.textWidth(u), hgt = cv.fontHeight();
        int rx = 120 - w / 2 - 9, ry = 134 - hgt / 2 + 10;
        cv.fillSmoothCircle(rx, ry, 5, C_TEXT);
        cv.fillSmoothCircle(rx, ry, 2, cv.color565(20, 26, 44));
      }
    }
  }
  if (holdStartMs) {
    uint32_t held = millis() - holdStartMs;
    if (held > 1200) {
      float frac = min(1.0f, (held - 1200) / 3800.0f);
      cv.fillArc(120, 120, 112, 119, -90, -90 + 360 * frac, cv.color565(255, 80, 60));
      cv.fillSmoothRoundRect(40, 100, 160, 40, 12, cv.color565(40, 10, 10));
      centerText("hold to reset Wi-Fi", 120, &fonts::DejaVu12, C_TEXT);
    }
  }
}

void render() {
  cv.fillScreen(C_BG);
  if (portalMode) {
    pagePortal();
  } else {
    if (page == 0) pageNow();
    else if (page == 1) pageHours();
    else pageDay(page - 1);
    drawPageDots();
    drawStaleMark();
  }
  drawOverlays();
  cv.pushSprite(0, 0);
}

// ------------------------------------------------------------ LEDs + brightness
void applyLeds() {
  uint8_t r = 0, g = 0, b = 0;
  if (haveData) {
    switch (iconFor(wNow.code, wNow.day)) {
      case IK_SUN:          r = 255; g = 150; b = 20;  break;
      case IK_MOON:         r = 30;  g = 40;  b = 160; break;
      case IK_PARTLY_DAY:   r = 230; g = 170; b = 90;  break;
      case IK_PARTLY_NIGHT: r = 60;  g = 70;  b = 150; break;
      case IK_CLOUD:        r = 110; g = 140; b = 170; break;
      case IK_FOG:          r = 120; g = 120; b = 130; break;
      case IK_DRIZZLE:      r = 40;  g = 120; b = 220; break;
      case IK_RAIN:         r = 20;  g = 80;  b = 255; break;
      case IK_SLEET:        r = 120; g = 160; b = 255; break;
      case IK_SNOW:         r = 200; g = 220; b = 255; break;
      case IK_STORM:        r = 150; g = 40;  b = 255; break;
    }
  } else {
    r = 40; g = 40; b = 40;
  }
  leds.setBrightness(LED_LEVELS[brightLevel]);
  for (int i = 0; i < NUM_LEDS; i++) leds.setPixelColor(i, leds.Color(r, g, b));
  leds.show();
}

void applyBrightness() {
  ledcWrite(PIN_BACKLIGHT, BL_LEVELS[brightLevel]);
  applyLeds();
}

void loadSettings() {
  prefs.begin("disp", true);
  brightLevel = prefs.getUChar("bright", DEFAULT_LEVEL);
  useF = prefs.getBool("useF", true);
  prefs.end();
  if (brightLevel >= NUM_LEVELS) brightLevel = DEFAULT_LEVEL;
}

void saveSettings() {
  prefs.begin("disp", false);
  prefs.putUChar("bright", brightLevel);
  prefs.putBool("useF", useF);
  prefs.end();
}

// ------------------------------------------------------------ Wi-Fi + setup portal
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
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(100);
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
  String pageHtml =
    "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>WeatherKnob setup</title><style>body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:0 12px}"
    "input,button{width:100%;padding:10px;margin:6px 0 14px;font-size:16px;box-sizing:border-box}</style></head><body>"
    "<h2>WeatherKnob Wi-Fi</h2><form method='POST' action='/save'>"
    "<label>Network</label><input name='ssid' list='nets' required autocomplete='off'><datalist id='nets'>";
  for (int i = 0; i < n; i++) pageHtml += "<option value=\"" + htmlEscape(WiFi.SSID(i)) + "\">";
  pageHtml += "</datalist><label>Password</label><input name='pass' type='password'>"
              "<button type='submit'>Save</button></form>";
  if (n <= 0) pageHtml += "<p>No networks found; type the name in.</p>";
  pageHtml += "</body></html>";
  WiFi.scanDelete();
  server.send(200, "text/html", pageHtml);
}

void handleSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();
  if (ssid.length() == 0) { server.send(400, "text/plain", "Network name is required"); return; }
  saveCreds(ssid, pass);
  server.send(200, "text/html",
              "<!DOCTYPE html><html><body style='font-family:sans-serif'><h2>Saved</h2>"
              "<p>The display is restarting and will join your network.</p></body></html>");
  delay(1500);
  ESP.restart();
}

void handleRedirect() {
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
  Serial.printf("Setup hotspot '%s' up at %s\n", SETUP_AP_NAME, WiFi.softAPIP().toString().c_str());
  dirty = true;
}

// ------------------------------------------------------------ weather fetch
bool fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) return false;
  char url[520];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
           "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,wind_speed_10m"
           "&hourly=temperature_2m,weather_code,precipitation_probability,is_day&forecast_hours=12"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
           "&forecast_days=7&timezone=auto&timeformat=unixtime&temperature_unit=fahrenheit&wind_speed_unit=mph",
           LATITUDE, LONGITUDE);

  WiFiClientSecure client;
  client.setInsecure();               // public weather data, no cert pinning
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("Weather request failed: HTTP %d (%s)\n", code, http.errorToString(code).c_str());
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) { Serial.printf("Weather JSON error: %s\n", err.c_str()); return false; }

  JsonObject cur = doc["current"];
  if (cur.isNull()) { Serial.println("Weather reply had no 'current' block"); return false; }
  wNow.temp  = cur["temperature_2m"] | 0.0f;
  wNow.feels = cur["apparent_temperature"] | wNow.temp;
  wNow.hum   = cur["relative_humidity_2m"] | 0;
  wNow.wind  = cur["wind_speed_10m"] | 0.0f;
  wNow.code  = cur["weather_code"] | 0;
  wNow.day   = (cur["is_day"] | 1) != 0;

  JsonObject h = doc["hourly"];
  JsonArray ht = h["time"];
  nHours = min((int)ht.size(), 12);
  for (int i = 0; i < nHours; i++) {
    wHours[i].t    = (time_t)(ht[i].as<long long>());
    wHours[i].temp = h["temperature_2m"][i] | 0.0f;
    wHours[i].code = h["weather_code"][i] | 0;
    wHours[i].pop  = h["precipitation_probability"][i] | 0;
    wHours[i].day  = (h["is_day"][i] | 1) != 0;
  }

  JsonObject d = doc["daily"];
  JsonArray dt = d["time"];
  nDays = min((int)dt.size(), 7);
  for (int i = 0; i < nDays; i++) {
    wDays[i].t    = (time_t)(dt[i].as<long long>());
    wDays[i].code = d["weather_code"][i] | 0;
    wDays[i].hi   = d["temperature_2m_max"][i] | 0.0f;
    wDays[i].lo   = d["temperature_2m_min"][i] | 0.0f;
    wDays[i].pop  = d["precipitation_probability_max"][i] | 0;
    wDays[i].rise = (time_t)(d["sunrise"][i].as<long long>());
    wDays[i].set  = (time_t)(d["sunset"][i].as<long long>());
  }
  haveData = true;
  lastFetchOk = millis();
  Serial.printf("Weather: %.1fF code %d day %d, %d hours, %d days\n", wNow.temp, wNow.code, wNow.day, nHours, nDays);
  applyLeds();
  dirty = true;
  return true;
}

// ------------------------------------------------------------ knob button
// press = brightness, double press = F/C, hold 5 s = forget Wi-Fi
void handleButton() {
  static bool lastRaw = false, stable = false;
  static uint32_t lastChange = 0, downSince = 0, lastRelease = 0;
  static uint8_t clicks = 0;
  bool raw = digitalRead(PIN_ENC_SW) == LOW;
  if (raw != lastRaw) { lastRaw = raw; lastChange = millis(); }
  if (millis() - lastChange >= 25 && raw != stable) {
    stable = raw;
    lastInputMs = millis();
    if (stable) {
      downSince = millis();
      holdStartMs = downSince;
    } else {
      holdStartMs = 0;
      dirty = true;
      if (millis() - downSince < 800) { clicks++; lastRelease = millis(); }
    }
  }
  if (stable) {
    static uint32_t lastHoldDraw = 0;
    if (millis() - downSince > 1200 && millis() - lastHoldDraw > 50) { lastHoldDraw = millis(); dirty = true; }
    if (millis() - downSince > 5000) {
      Serial.println("Knob held: clearing Wi-Fi settings");
      clearCreds();
      cv.fillScreen(C_BG);
      centerText("Wi-Fi cleared", 110, &fonts::DejaVu18, C_TEXT);
      centerText("restarting...", 135, &fonts::DejaVu12, C_DIM);
      cv.pushSprite(0, 0);
      delay(800);
      ESP.restart();
    }
  }
  if (clicks && !stable && millis() - lastRelease > 350) {
    if (clicks >= 2) {
      useF = !useF;
      overlay = OV_UNITS;
    } else {
      brightLevel = (brightLevel + 1) % NUM_LEVELS;
      applyBrightness();
      overlay = OV_BRIGHT;
    }
    clicks = 0;
    saveSettings();
    overlayUntil = millis() + 1300;
    dirty = true;
  }
}

// ------------------------------------------------------------ setup / loop
void setup() {
  Serial.begin(115200);

  pinMode(PIN_POWER_LED, OUTPUT);
  digitalWrite(PIN_POWER_LED, LOW);
  pinMode(PIN_RAIL1, OUTPUT);
  pinMode(PIN_RAIL2, OUTPUT);
  digitalWrite(PIN_RAIL1, HIGH);
  digitalWrite(PIN_RAIL2, HIGH);

  pinMode(PIN_ENC_A, INPUT);
  pinMode(PIN_ENC_B, INPUT);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  encLast = ((uint8_t)digitalRead(PIN_ENC_A) << 1) | (uint8_t)digitalRead(PIN_ENC_B);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), encoderISR, CHANGE);

  loadSettings();

  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.fillScreen(TFT_BLACK);
  ledcAttach(PIN_BACKLIGHT, 5000, 8);

  cv.setColorDepth(16);
  cv.setPsram(true);
  if (!cv.createSprite(240, 240)) {                 // no PSRAM? fall back to 8-bit in internal RAM
    Serial.println("16-bit canvas failed (is PSRAM set to OPI?) - using 8-bit");
    cv.setPsram(false);
    cv.setColorDepth(8);
    cv.createSprite(240, 240);
  }
  initColors();

  leds.begin();
  // LED self-test: red, green, blue
  leds.setBrightness(40);
  const uint32_t test[] = { leds.Color(255, 0, 0), leds.Color(0, 255, 0), leds.Color(0, 0, 255) };
  for (uint32_t c : test) { leds.fill(c); leds.show(); delay(300); }
  applyBrightness();

  cv.fillScreen(C_BG);
  drawIcon(120, 95, 34, IK_PARTLY_DAY);
  centerText("WeatherKnob", 160, &fonts::DejaVu24, C_TEXT);
  centerText("connecting...", 188, &fonts::DejaVu12, C_DIM);
  cv.pushSprite(0, 0);

  loadCreds();
  if (!connectWiFi(20000)) {
    startPortal();
    return;
  }
  Serial.printf("Connected to %s, IP %s\n", savedSsid.c_str(), WiFi.localIP().toString().c_str());
  configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov");
  fetchWeather();
  lastInputMs = millis();
}

void loop() {
  static uint32_t lastWxTry = 0, lastMinuteDraw = 0;
  static int lastMin = -1;

  handleButton();

  int32_t d = takeDetents();
  if (d != 0 && !portalMode) {
    page = ((page + d) % NUM_PAGES + NUM_PAGES) % NUM_PAGES;
    lastInputMs = millis();
    dirty = true;
  }

  if (portalMode) {
    dns.processNextRequest();
    server.handleClient();
    if (savedSsid.length() && millis() - portalStartedMs > SETUP_TIMEOUT_MS) ESP.restart();
  } else {
    if (page != 0 && millis() - lastInputMs > IDLE_HOME_MS) { page = 0; dirty = true; }

    uint32_t wait = haveData ? WEATHER_EVERY_MS : RETRY_EVERY_MS;
    if (millis() - lastWxTry >= wait) {
      lastWxTry = millis();
      if (connectWiFi(10000)) fetchWeather();
    }
    if (timeValid()) {
      struct tm tmv; time_t now = time(nullptr); localtime_r(&now, &tmv);
      if (tmv.tm_min != lastMin) { lastMin = tmv.tm_min; dirty = true; }
    } else if (millis() - lastMinuteDraw > 1000) {
      lastMinuteDraw = millis(); dirty = true;
    }
  }

  static bool overlayWasOn = false;
  bool overlayOn = millis() < overlayUntil;
  if (overlayWasOn && !overlayOn) dirty = true;      // clear the overlay when it times out
  overlayWasOn = overlayOn;

  if (dirty) { dirty = false; render(); }
  delay(5);
}
