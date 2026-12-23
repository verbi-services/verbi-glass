// The board: which microphone, which display, which button. One folder per board under boards/, and the
// build compiles exactly one of them (build_src_filter in platformio.ini).
//   boards/tglass/   LILYGO T-Glass V2: its PDM microphone, the prism, the touch spot, the battery
//   boards/bare/     any ESP32-S3 board with a microphone wired to it: captions on serial, the BOOT button
// To add a board: copy boards/bare/, change what the functions return, add an environment to platformio.ini.
#pragma once
#include "mic.h"
#include "display.h"

namespace board {
const char *name();
bool begin();        // power and pins, before the microphone and the display. false: the board did not answer
Mic &mic();
Display &display();
bool buttonDown();   // the one button: a tap moves to the next caption language, a hold shows the words as heard
bool battery(int &percent, unsigned &millivolts);   // false: this board cannot tell
uint32_t logWaitMs();   // how long a write to serial may wait for the computer to read it (0: never waits)
void logDiag();         // every 5 s, with STATS: the board's own line, if it has one
}
