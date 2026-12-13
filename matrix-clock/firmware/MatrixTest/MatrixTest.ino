// MatrixTest.ino - find the right MAX7219 module type and check the chain.
// Same wiring as the clock: D10 -> DIN, D8 -> CLK, D7 -> CS, 5V, GND.
//
// Uses slow software SPI (bit-banged) instead of the 8 MHz hardware SPI, which
// is far more forgiving of 3.3 V logic and long jumper wires.
//
// Every 8 seconds it switches to the next module type and shows each module's
// chain number (0-7) in that module:
//   type 1 GENERIC_HW, 2 FC16_HW, 3 PAROLA_HW, 4 ICSTATION_HW
// The type number is also shown as a bar of that many lit dots along the
// bottom edge of every module, and printed to Serial Monitor (115200).
//
// Note which type makes every digit upright and readable left-to-right, and
// which physical module shows which number.

#include <MD_MAX72xx.h>

#define MAX_DEVICES 8
#define DATA_PIN    D10
#define CLK_PIN     D8
#define CS_PIN      D7

MD_MAX72XX mx(MD_MAX72XX::GENERIC_HW, DATA_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);

const MD_MAX72XX::moduleType_t TYPES[] = {
  MD_MAX72XX::GENERIC_HW, MD_MAX72XX::FC16_HW, MD_MAX72XX::PAROLA_HW, MD_MAX72XX::ICSTATION_HW };
const char *NAMES[] = { "GENERIC_HW", "FC16_HW", "PAROLA_HW", "ICSTATION_HW" };

void showType(uint8_t t) {
  mx.setModuleType(TYPES[t]);
  mx.control(MD_MAX72XX::TEST, MD_MAX72XX::OFF);
  mx.control(MD_MAX72XX::SHUTDOWN, MD_MAX72XX::OFF);
  mx.control(MD_MAX72XX::INTENSITY, 1);
  mx.clear();
  for (uint8_t d = 0; d < MAX_DEVICES; d++) {
    mx.setChar(d * 8 + 6, '0' + d);                 // chain number in this module
    for (uint8_t i = 0; i <= t; i++)                 // type marker: t+1 dots on the bottom row
      mx.setPoint(7, d * 8 + 7 - i, true);
  }
  Serial.printf("Type %u: %s\n", t + 1, NAMES[t]);
}

void setup() {
  Serial.begin(115200);
  mx.begin();
}

void loop() {
  for (uint8_t t = 0; t < 4; t++) {
    showType(t);
    delay(8000);
  }
}
