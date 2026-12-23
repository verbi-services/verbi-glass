// The audio between the microphone and the socket: one writer (the mic task), one reader (the net task).
// When it is full the oldest audio is overwritten, so after a stall the newest audio is what goes out.
#pragma once
#include <Arduino.h>

class AudioRing {
public:
    bool begin(size_t cap)   // in PSRAM when the chip has it, else on the ordinary heap
    {
        buf_ = (uint8_t *)(psramFound() ? ps_malloc(cap) : malloc(cap));
        cap_ = cap;
        lock_ = xSemaphoreCreateMutex();
        return buf_ && lock_;
    }
    void write(const uint8_t *src, size_t n)
    {
        xSemaphoreTake(lock_, portMAX_DELAY);
        for (size_t done = 0; done < n;) {
            size_t chunk = min(n - done, cap_ - head_);
            memcpy(buf_ + head_, src + done, chunk);
            head_ = (head_ + chunk) % cap_;
            done += chunk;
        }
        size_ += n;
        if (size_ > cap_) {
            dropped_ += size_ - cap_;
            size_ = cap_;
        }
        xSemaphoreGive(lock_);
    }
    bool read(uint8_t *dst, size_t n)
    {
        xSemaphoreTake(lock_, portMAX_DELAY);
        bool ok = size_ >= n;
        if (ok) {
            size_t tail = (head_ + cap_ - size_) % cap_;
            for (size_t done = 0; done < n;) {
                size_t chunk = min(n - done, cap_ - tail);
                memcpy(dst + done, buf_ + tail, chunk);
                tail = (tail + chunk) % cap_;
                done += chunk;
            }
            size_ -= n;
        }
        xSemaphoreGive(lock_);
        return ok;
    }
    void keepNewest(size_t n)   // forget all but the newest n bytes: old sound nobody is waiting for
    {
        xSemaphoreTake(lock_, portMAX_DELAY);
        if (size_ > n) size_ = n;
        xSemaphoreGive(lock_);
    }
    size_t capacity() const { return cap_; }
    size_t dropped() const { return dropped_; }
    size_t fill() const { return size_; }

private:
    uint8_t *buf_ = nullptr;
    size_t cap_ = 0, head_ = 0, size_ = 0, dropped_ = 0;
    SemaphoreHandle_t lock_ = nullptr;
};
