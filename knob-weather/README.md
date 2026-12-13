# Knob weather

A weather clock for the **Elecrow CrowPanel 1.28" HMI ESP32 Rotary Display**
(ESP32-S3R8, 240×240 round GC9A01 screen, rotary knob, 5 WS2812 LEDs), plus a
3D-printable enclosed desk holder that sits it at 45°.

<p align="center">
  <img src="../docs/renders/knob_front.png" width="49%" alt="front">
  <img src="../docs/renders/knob_side.png" width="49%" alt="side">
</p>

![screens](../docs/knob_screens.png)

## What it does

| Control | Action |
|---|---|
| Turn the knob | Now → next 12 hours (clock-face layout, rain chance on the rim) → Tomorrow → next 5 days |
| Press | Cycle 5 brightness levels (screen + LEDs) |
| Double-press | Switch °F / °C |
| Hold 5 s | Forget Wi-Fi and restart into setup |
| 45 s idle | Back to the Now page |

The ring LEDs glow the colour of the current weather. Forecast data comes from
[Open-Meteo](https://open-meteo.com) (free, no API key). A small red dot at the
top of the screen means the data is missing or more than 40 minutes old.

## Firmware

`firmware/KnobWeather/` — open `KnobWeather.ino` in Arduino IDE.

**Board:** ESP32S3 Dev Module
- USB CDC On Boot: Enabled
- USB Mode: Hardware CDC and JTAG
- Flash Size: 16MB (128Mb)
- PSRAM: OPI PSRAM
- Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)

**Libraries:** LovyanGFX, ArduinoJson (7.x), Adafruit NeoPixel

Compile-tested on ESP32 Arduino core 3.3.8 (the version Elecrow's examples use)
and 4.0.0 with LovyanGFX 1.3.1.

**First boot:** join the open hotspot `WeatherKnob-Setup`, open
`http://192.168.4.1`, pick your network and enter the password. Credentials are
stored in flash, never in the source.

**Settings** at the top of the sketch: latitude/longitude, time zone,
12/24-hour clock, `SCREEN_ROTATION` (0–3, to match how it sits in the holder)
and `KNOB_REVERSE` (if clockwise goes the wrong way).

Pin map and display setup are taken from Elecrow's factory firmware for this
board (power rails GPIO1/2 high, GC9A01 on SPI2 SCLK 10 / MOSI 11 / DC 3 / CS 9 /
RST 14, backlight GPIO46, encoder A 45 / B 42 / push 41, WS2812 on GPIO48).

## Holder

![holder](../docs/knob_holder_preview.png)
![back](../docs/renders/knob_back.png)

`holder/crow_holder_body.stl` and `holder/crow_holder_plate.stl`

- Holds only the lower ~7 mm of the clear housing (three crush ribs), so the
  knob turns freely and the LED glow band stays visible.
- Seat the device with its **USB-C toward the top of the slope**; there is a
  26 mm pocket behind it for a straight USB-C plug, and the cable exits through
  a notch at the back.
- Print the body upright on its open bottom, the plate flat. No supports needed:
  the overhangs are about 45° (50° at most).
- Close it with 4 × M3×8 button-head screws. They self-tap into 8 mm pilots, and
  the heads sit flush in recesses in the plate.
- White or translucent PETG lets the LED glow spill into the cup.

`holder/crow_holder.py` regenerates the STLs (Python, `manifold3d` + `trimesh`).
Its dimensions come from Elecrow's official STEP model of the device; put a mesh
export of `00-irad-128.stp` next to it as `device_model.stl` to enable the
fit checks.

## Status

The firmware compiles cleanly, and every screen above was rendered from the
sketch's own drawing code with real forecast data. It has not run on the
hardware yet, so expect `SCREEN_ROTATION` / `KNOB_REVERSE` tweaks on first flash.
