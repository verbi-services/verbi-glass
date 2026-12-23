// The microphone, as the rest of the firmware sees it: 16 kHz, mono, 16-bit samples.
// To use another microphone, write a class with these calls and return it from your board's mic().
// mic_i2s.cpp covers the two common kinds (a PDM microphone, and a standard I2S one such as the INMP441).
#pragma once
#include <Arduino.h>

class Mic {
public:
    virtual ~Mic() {}
    virtual bool begin() = 0;
    // Fills dst with up to `samples` samples and waits until they are there. Called from the mic task only.
    virtual bool read(int16_t *dst, size_t samples, size_t *got) = 0;
    // The capture task removes the microphone's DC offset, then multiplies by this.
    virtual float gain() const { return 1.0f; }
    virtual const char *name() const = 0;
};
