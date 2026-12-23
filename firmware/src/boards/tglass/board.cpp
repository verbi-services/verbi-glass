// LILYGO T-Glass V2: ESP32-S3 FN4R2 (4 MB flash, 2 MB PSRAM), a PDM microphone, the prism (JD9613 AMOLED),
// a touch spot on the arm, the BOOT button, a battery. Board support is LilyGO's library
// (../lilygo-t-glass-v2, with our patch).
#include "../../board.h"
#include "../../mic_i2s.h"
#include "tglass.h"

LilyGo_Class glass;

namespace board {

const char *name() { return "T-Glass V2"; }

bool begin()
{
    prismWatchDriverLog();
    if (!glass.begin()) return false;
    pinMode(BOARD_BOOT_PIN, INPUT_PULLUP);
    return true;
}

Mic &mic()
{
    // +12 dB: this microphone is quiet.
    static I2sMic mic({"T-Glass PDM", true, BOARD_MIC_CLOCK, -1, BOARD_MIC_DATA, true, 4.0f});
    return mic;
}

Display &display() { return prismDisplay(); }

// The BOOT button on GPIO 0 (LOW while pressed), and the touch spot on GPIO 14.
bool buttonDown() { return digitalRead(BOARD_BOOT_PIN) == LOW || glass.isPressed(); }

bool battery(int &percent, unsigned &millivolts)   // about 40 ms of ADC reads
{
    percent = constrain(glass.getBatteryPercent(), 0, 100);
    millivolts = glass.getBattVoltage();
    return true;
}

uint32_t logWaitMs() { return 0; }   // never wait on USB: on battery nobody reads the log

void logDiag()
{
    Serial.printf("BUTTONS boot=%d touch_raw=%u touch=%d\n", digitalRead(BOARD_BOOT_PIN) == LOW,
                  (unsigned)touchRead(BOARD_TOUCH_BUTTON), (int)glass.isPressed());
}

}   // namespace board
