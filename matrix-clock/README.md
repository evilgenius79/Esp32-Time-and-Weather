# Matrix clock

Time and outside temperature on eight MAX7219 8×8 LED modules (two rows of
four), plus a weather icon on an 8×8 WS2812 RGB panel above them.

<p align="center">
  <img src="../docs/renders/matrix_front.png" width="49%" alt="front">
  <img src="../docs/renders/matrix_back.png" width="49%" alt="back">
</p>

![case parts](../docs/matrix_case_preview.png)

## Hardware

- Seeed Studio XIAO ESP32-C6
- Seeed LED Driver Board for XIAO (12 V input, 5 V buck, level shifter on A0)
- 8 × MAX7219 8×8 modules, chained (top row of four, then bottom row of four)
- 8×8 WS2812 (64 LED) panel
- 12 V DC adapter (5.5 mm barrel)
- Optional momentary push button for the case

## Wiring

**MAX7219 chain**, from the driver board's 10-pin header:

| Header | MAX7219 |
|---|---|
| 5V | VCC |
| GND | GND |
| D10 | DIN |
| D8 | CLK |
| D7 | CS |

The bottom row's **DIN** takes the top row's **DOUT**. Joining DOUT to DOUT
lights every dot in the bottom row.

**WS2812 panel**, from the 4-pin screw terminal: 5V → 5V, GND → GND, A0 → DIN.
The terminal's 5 V and the A0 level shifter run from the board's buck
converter, so the **12 V input must be connected** for the RGB panel. USB alone
won't light it.

**Case button:** a plain momentary button between header pins **D1** and
**GND**. No resistor is needed; the sketch uses the internal pull-up. The XIAO's
own BOOT button does the same job. The case has no button hole, so drill one
where you want it.

## Firmware

`firmware/MatrixClockTemp/MatrixClockTemp.ino`

- **Board:** esp32 by Espressif → `XIAO_ESP32C6` (built on core 4.0.0). The
  sketch uses most of the default partition; choose a larger app partition
  (e.g. Huge APP) if you add features.
- **Libraries:** MD_Parola, MD_MAX72XX, Adafruit NeoPixel.
- The MAX7219s are driven with software SPI. The 8 MHz hardware SPI was
  unreliable with 3.3 V logic and jumper wires.

**Controls:** short press = next brightness level (4 levels, shown as `BRT n`);
hold 5 s = forget Wi-Fi.

**On boot** the RGB panel flashes red, green, blue as a self-test (this also
confirms the colour order).

### Settings at the top of the sketch

| Setting | What it's for |
|---|---|
| `LATITUDE`, `LONGITUDE`, `TZ_INFO`, `USE_12_HOUR` | location, time zone, clock format |
| `MATRIX_LEVELS`, `ICON_LEVELS` | brightness steps for the matrices (0–15) and the RGB panel (0–255) |
| `REVERSE_MODULE_ORDER` | matrix orientation. `1` is for modules whose data enters on the left (ICSTATION_HW type, mirrored per row) |
| `ICON_ROTATE`, `ICON_MIRROR`, `SERPENTINE` | match the icon to how the RGB panel is mounted |
| `CLOUD_R/G/B` | cloud grey. Light bouncing inside a coloured case can tint it, so adjust to taste |

### MatrixTest

`firmware/MatrixTest/MatrixTest.ino` cycles through the four MAX7219 module
types every 8 seconds and shows each module's chain number. Use it to find
the type that draws upright digits (on the original build: type 4,
ICSTATION_HW) and the chain order, then set the clock sketch to match.

## Case

`case/front_shell.stl`, `case/back_lid.stl`, `case/icon_grid.stl` (version 3)

- About 185 × 144 × 35 mm overall.
- The front shell holds the matrix block (131 × 66 mm, with stops at all four
  corners) and has a "hat" on top for the RGB panel.
- The back lid has 8 press posts, one per module, which stop 1 mm short of the
  module backs. Add 1–2 mm foam pads to them. It also has the controller pocket
  (mount the board on foam tape) and a 10 mm hole for the 12 V plug.
- `icon_grid.stl` is an optional 8×8 light grid between the hat window and the
  panel, to keep each pixel crisp. A sheet of frosted diffuser plastic over the
  front softens it.
- **Screws:** 6 × M3×10 button head, self-tapping into the 2.6 mm pilots.
- **Printing:** print the front shell face-down, the lid and grid flat.

`case/matrix_clock_case.py` regenerates the parts. All measurements are at the
top of the file, and it prints an interference check for every part when run.
