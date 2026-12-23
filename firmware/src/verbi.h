// The net task (core 0): Wi-Fi, the live socket to Verbi, 100 ms audio frames out of the ring, Verbi's
// replies handed on. This file knows Verbi's protocol and nothing about translation or the display.
// A send can stall: Verbi stops reading for up to about 2 min when it is behind, and uploads stall on their
// own too. The task then waits (up to 150 s) while the ring keeps the newest audio.
#pragma once
#include "audio_ring.h"

namespace verbi {

// What Verbi sends, handed on. All of these are called on the net task.
struct Handlers {
    // An utterance, numbered here. `spoken` is the language Verbi detected for it ("en", "fr", ...), or ""
    // when it did not say or was not sure.
    void (*caption)(int32_t id, const char *text, float start, float end, const char *spoken);
    // The punctuation that ends caption `id`. Verbi sends it after the caption, once it has heard the speech
    // that follows (`mark_before`, on a later transcript frame or on the final).
    void (*mark)(int32_t id, const char *mark);
    void (*sound)(int id, const char *kind, bool open, float durationSec);   // music, singing, everyday sounds
    void (*scaling)(bool on);       // Verbi began / finished scaling up for this stream
    void (*connection)(bool up);    // the socket opened / was lost (once per lost connection, not per retry)
};

void begin(AudioRing &ring, const Handlers &handlers);
bool live();   // the socket is open and the start frame is sent

struct Stats {
    uint32_t sentBytes, sendFails;         // since start
    uint32_t slowSends, blockedMs, rx;     // since the last call: sends over 0.3 s, their time, frames received
    float billedSec;                       // billed speech since start
};
Stats takeStats();

// Handles one frame as if Verbi had sent it (the serial 's' / 'S' test of the scaling-up meter).
void testFrame(const char *json);

}   // namespace verbi
