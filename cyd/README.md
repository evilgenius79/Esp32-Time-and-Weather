# CYD version (planned)

A colour-screen take on the weather clock for "Cheap Yellow Display" ESP32
boards. So far there are only design mockups; there is no firmware yet.

## Boards on hand

| Board | Screen | Touch | Notes |
|---|---|---|---|
| ESP32-2432S028, USB-C + micro-USB ("CYD2USB") | 2.8" 320×240 | XPT2046 resistive | Colours come out inverted (needs `invertDisplay`) and need a gamma fix. Pins per the witnessmenow CYD notes: TFT DC 2, MISO 12, MOSI 13, SCK 14, CS 15, backlight 21; touch CLK 25, MOSI 32, CS 33, IRQ 36, MISO 39; RGB LED 4/16/17 (active low); light sensor 34 |
| Guition JC2432W328 | 2.8" ST7789 240×320 | CST820/CST816 capacitive (I2C SDA 33, SCL 32) | Battery connector and switch |
| 3.5" CYD | 3.5" | — | Not yet identified |

Check pins against the specific board's schematic before flashing; CYD
variants differ.

## Mockups

`mockups/` holds the screen layouts (2.8" and 3.5", day / night / forecast /
air-quality pages) and three case concepts: retro TV, monolith and hooded cube.
They were made in Claude's design canvas (`*.dc.html` + `canvas.json`) and are
kept here as the reference for the real build.

To build a case, measure the chosen board's outline, its mounting holes, and
where the USB port, battery plug and speaker sit.
