# ESP32 Time and Weather

Desk clocks that show the time, the outside temperature and the forecast,
built on ESP32 boards with 3D-printed cases. Weather comes from
[Open-Meteo](https://open-meteo.com): free, with no API key or account.

| Build | Hardware | Status |
|---|---|---|
| [**Matrix clock**](matrix-clock/) | XIAO ESP32-C6, Seeed LED Driver Board, 8 × MAX7219 8×8 modules, 8×8 WS2812 panel | Built and working |
| [**Knob weather**](knob-weather/) | Elecrow CrowPanel 1.28" round rotary display (ESP32-S3) | Firmware compiles; holder ready to print; not yet tested on hardware |
| [**CYD version**](cyd/) | "Cheap Yellow Display" 2.8" / 3.5" ESP32 boards | Design mockups only |

<p align="center">
  <img src="docs/renders/matrix_front.png" width="49%" alt="Matrix clock render">
  <img src="docs/renders/knob_front.png" width="49%" alt="Knob weather render">
</p>

## Shared features

- **No Wi-Fi details in the code.** On first boot (or after a reset) each clock
  opens its own open hotspot. Join it from a phone, open `http://192.168.4.1`,
  pick your network and type the password. It is stored in the board's flash.
- **Location and time zone** are set at the top of each sketch (default:
  Rushville, Indiana, US Eastern with DST), with a 12/24-hour option.
- **Weather refresh** every 10 minutes; time from NTP.
- **Button control:** a short press steps through brightness levels (saved
  across power cycles); a 5-second hold forgets Wi-Fi and reopens the hotspot.

## Repository layout

```
matrix-clock/
  firmware/MatrixClockTemp/   the clock sketch
  firmware/MatrixTest/        diagnostic: finds the MAX7219 module type and chain order
  case/                       front shell, back lid, icon grid STLs + parametric generator
knob-weather/
  firmware/KnobWeather/       the sketch for the CrowPanel 1.28" rotary display
  holder/                     45° desk holder STLs + parametric generator
cyd/
  mockups/                    screen and case concepts for the CYD boards
docs/                         preview images and 3D renders
tools/                        scripts that make the 3D renders
```

Both case generators are Python (`pip install manifold3d trimesh`); run them
to regenerate the STLs after changing the measurements at the top.

The renders in `docs/renders/` come from `tools/render_matrix.py` and
`tools/render_knob.py`. They use the generators' own geometry, the real display
content (the matrix shows the clock's font and icon bitmaps; the knob's screen is
the firmware's actual drawing output), and run headless with
`pip install pyrender pillow "PyOpenGL>=3.1.7"`.
