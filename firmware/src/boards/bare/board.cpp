// A bare ESP32-S3 board with a microphone wired to it: no screen, no battery gauge. The captions go to the
// serial port (display_serial.cpp); the BOOT button taps to the next caption language.
// The microphone is set in platformio.ini (the MIC_* flags of the environment); these are the fallbacks.
#include "../../board.h"
#include "../../mic_i2s.h"
#include "../../display_serial.h"

#ifndef MIC_PDM
#define MIC_PDM 0          // 0: a standard I2S microphone (INMP441 and the like). 1: a PDM microphone
#endif
#ifndef MIC_PIN_CLK
#define MIC_PIN_CLK 4      // I2S: SCK / BCLK. PDM: CLK
#endif
#ifndef MIC_PIN_WS
#define MIC_PIN_WS 5       // I2S: WS / LRCL. PDM: not used
#endif
#ifndef MIC_PIN_DATA
#define MIC_PIN_DATA 6     // SD / DOUT / DATA
#endif
#ifndef MIC_RIGHT
#define MIC_RIGHT 0        // 1: the microphone answers on the right channel (its L/R or SELECT pin is high)
#endif
#ifndef MIC_GAIN
#define MIC_GAIN 4.0f      // watch "lvl" and "clip" in the STATS line: speech should sit around -40..-20 with clip=0
#endif
#ifndef BUTTON_PIN
#define BUTTON_PIN 0       // the BOOT button, LOW while pressed
#endif

namespace board {

const char *name() { return "bare ESP32-S3"; }

bool begin()
{
    pinMode(BUTTON_PIN, INPUT_PULLUP);
    return true;
}

Mic &mic()
{
    static I2sMic mic({MIC_PDM ? "PDM microphone" : "I2S microphone", MIC_PDM != 0, MIC_PIN_CLK, MIC_PIN_WS,
                       MIC_PIN_DATA, MIC_RIGHT != 0, MIC_GAIN});
    return mic;
}

Display &display()
{
    static SerialDisplay display;
    return display;
}

bool buttonDown() { return digitalRead(BUTTON_PIN) == LOW; }

bool battery(int &, unsigned &) { return false; }

// The captions are on serial here, so a write may wait a little for the computer to read (on a board's
// native USB port; a UART port waits by itself).
uint32_t logWaitMs() { return 50; }

void logDiag() {}

}   // namespace board
