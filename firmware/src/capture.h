// The mic task (core 0): 20 ms blocks from the microphone -> its DC offset removed, gain added -> the audio ring.
#pragma once
#include "mic.h"
#include "audio_ring.h"

namespace capture {
bool begin(Mic &mic, AudioRing &ring);   // starts the microphone and the task. false: no microphone

struct Stats {
    float levelDb;   // level before gain, dBFS, over the last 100 ms
    int peak;        // loudest sample sent since the last call
    uint32_t clipped, blocks, shortReads;   // since start
};
Stats takeStats();

// The tap: a recording of exactly the audio being streamed (after DC removal and gain), for tools/tap.py.
bool armTap();              // false: no memory for it (it needs PSRAM), or one is already running
bool tapReady();
void writeTap(Print &out);  // WAVSTART <bytes>, the samples, WAVEND
}
