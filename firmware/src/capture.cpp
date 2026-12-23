#include "capture.h"
#include "config.h"

namespace {
Mic *gMic;
AudioRing *gRing;
const size_t kTapBytes = kTapSec * kRate * 2;
uint8_t *gTap = nullptr;
volatile size_t gTapFill = 0;
volatile bool gTapArmed = false;
volatile uint32_t gBlocks = 0, gShortReads = 0, gClipped = 0;
volatile int gPeakOut = 0;
volatile float gLevelDb = -96;

void micTask(void *)
{
    static int16_t block[kRate / 50];   // 20 ms
    const size_t want = sizeof(block) / sizeof(block[0]);
    const float gain = gMic->gain();
    float prevIn = 0, prevOut = 0;
    double levelSum = 0;
    int levelCount = 0;
    for (;;) {
        size_t n = 0;
        if (!gMic->read(block, want, &n) || n == 0) {
            gShortReads++;
            continue;
        }
        if (n != want) gShortReads++;
        gBlocks++;
        for (size_t i = 0; i < n; i++) {
            // DC blocker: a microphone can sit well off zero (the glasses' PDM one by about 1450 counts).
            float x = block[i];
            float y = x - prevIn + 0.995f * prevOut;
            prevIn = x;
            prevOut = y;
            levelSum += (double)y * y;
            float g = y * gain;
            if (g > 32767.0f || g < -32768.0f) gClipped++;
            block[i] = (int16_t)constrain(g, -32768.0f, 32767.0f);
            int a = abs((int)block[i]);
            if (a > gPeakOut) gPeakOut = a;
        }
        levelCount += n;
        if (levelCount >= kRate / 10) {
            double rms = sqrt(levelSum / levelCount);
            gLevelDb = rms > 0 ? 20.0 * log10(rms / 32768.0) : -96;
            levelSum = 0;
            levelCount = 0;
        }
        gRing->write((const uint8_t *)block, n * sizeof(int16_t));
        if (gTapArmed && gTapFill < kTapBytes) {
            size_t take = min(kTapBytes - gTapFill, n * sizeof(int16_t));
            memcpy(gTap + gTapFill, block, take);
            gTapFill += take;
        }
    }
}
}   // namespace

namespace capture {

bool begin(Mic &mic, AudioRing &ring)
{
    gMic = &mic;
    gRing = &ring;
    if (!mic.begin()) return false;
    if (psramFound()) gTap = (uint8_t *)ps_malloc(kTapBytes);
    xTaskCreatePinnedToCore(micTask, "mic", 4096, nullptr, 10, nullptr, 0);
    return true;
}

Stats takeStats()
{
    Stats s = {gLevelDb, gPeakOut, gClipped, gBlocks, gShortReads};
    gPeakOut = 0;
    return s;
}

bool armTap()
{
    if (!gTap || gTapArmed) return false;
    gTapFill = 0;
    gTapArmed = true;
    return true;
}

bool tapReady() { return gTapArmed && gTapFill >= kTapBytes; }

void writeTap(Print &out)
{
    out.printf("WAVSTART %u\n", (unsigned)kTapBytes);
    out.write(gTap, kTapBytes);
    out.print("\nWAVEND\n");
    gTapArmed = false;
}

}   // namespace capture
