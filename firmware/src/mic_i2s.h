// A microphone on the chip's I2S port: either kind, by its pins.
#pragma once
#include "mic.h"

struct I2sMicConfig {
    const char *name;
    bool pdm;            // true: a PDM microphone (clock + data). false: a standard I2S one (BCLK + WS + data)
    int clkPin;          // PDM: the clock. I2S: the bit clock (BCLK / SCK)
    int wsPin;           // I2S: word select (WS / LRCL). PDM: not used (-1)
    int dataPin;         // the microphone's data pin (DATA / SD / DOUT)
    bool rightChannel;   // the channel the microphone answers on (its L/R or SELECT pin)
    float gain;          // see Mic::gain()
};

class I2sMic : public Mic {
public:
    explicit I2sMic(const I2sMicConfig &cfg) : cfg_(cfg) {}
    bool begin() override;
    bool read(int16_t *dst, size_t samples, size_t *got) override;
    float gain() const override { return cfg_.gain; }
    const char *name() const override { return cfg_.name; }

private:
    I2sMicConfig cfg_;
};
