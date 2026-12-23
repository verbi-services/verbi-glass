#include "mic_i2s.h"
#include "config.h"
#include <driver/i2s.h>

static const i2s_port_t kPort = I2S_NUM_0;   // the ESP32-S3 takes PDM on port 0 only

bool I2sMic::begin()
{
    i2s_config_t c = {};
    c.sample_rate = kRate;
    c.channel_format = cfg_.rightChannel ? I2S_CHANNEL_FMT_ONLY_RIGHT : I2S_CHANNEL_FMT_ONLY_LEFT;
    c.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    c.dma_buf_count = 6;
    c.dma_buf_len = 512;
    i2s_pin_config_t p = {};
    p.mck_io_num = I2S_PIN_NO_CHANGE;
    p.data_out_num = I2S_PIN_NO_CHANGE;
    p.data_in_num = cfg_.dataPin;
    if (cfg_.pdm) {   // the port turns the microphone's bit stream into 16-bit samples itself
        c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM);
        c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
        c.communication_format = I2S_COMM_FORMAT_STAND_PCM_SHORT;
        c.use_apll = true;
        p.bck_io_num = I2S_PIN_NO_CHANGE;
        p.ws_io_num = cfg_.clkPin;   // in PDM mode the clock comes out of the word-select pin
    } else {          // 32-bit frames with the sample in the top bits (INMP441: 24 bits)
        c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
        c.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
        c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
        c.use_apll = false;
        p.bck_io_num = cfg_.clkPin;
        p.ws_io_num = cfg_.wsPin;
    }
    if (i2s_driver_install(kPort, &c, 0, nullptr) != ESP_OK) {
        Serial.println("ERR mic: the I2S driver did not start");
        return false;
    }
    if (i2s_set_pin(kPort, &p) != ESP_OK) {
        Serial.println("ERR mic: the pins were refused");
        return false;
    }
    return true;
}

bool I2sMic::read(int16_t *dst, size_t samples, size_t *got)
{
    size_t bytes = 0;
    if (cfg_.pdm) {
        const bool ok = i2s_read(kPort, dst, samples * sizeof(int16_t), &bytes, portMAX_DELAY) == ESP_OK;
        *got = bytes / sizeof(int16_t);
        return ok;
    }
    static int32_t raw[256];
    size_t done = 0;
    while (done < samples) {
        const size_t want = min(samples - done, sizeof(raw) / sizeof(raw[0]));
        if (i2s_read(kPort, raw, want * sizeof(int32_t), &bytes, portMAX_DELAY) != ESP_OK) break;
        const size_t n = bytes / sizeof(int32_t);
        for (size_t i = 0; i < n; i++) dst[done + i] = (int16_t)(raw[i] >> 16);   // the top 16 bits
        done += n;
        if (n < want) break;
    }
    *got = done;
    return done > 0;
}
