// Every number and name worth changing, in one place.
// (The prism's own look is at the top of boards/tglass/display_prism.cpp; a board's pins are in its folder.)
#pragma once
#include <Arduino.h>

// ---- Audio: 16 kHz mono 16-bit, what Verbi takes natively.
static const int kRate = 16000;
static const size_t kFrameBytes = kRate / 10 * 2;   // 100 ms per socket frame
static const uint32_t kRingSec = 30;                // audio held through a stalled send, with PSRAM
// Without PSRAM the ring comes out of the ordinary heap, which Wi-Fi and the two TLS connections also live in:
// they need about 120 KB at their peak (measured), of the 219 KB there is. 2 s is 64 KB.
static const uint32_t kRingSecNoPsram = 2;
static const uint32_t kTapSec = 8;                  // length of the 'r' recording (needs PSRAM)

// ---- Verbi. Live streams go to live.verbi.services, files to files.verbi.services, and the bare
// verbi.services transcribes nothing. Its Let's Encrypt chain ends at ISRG Root X2 / X1, both in root_ca.h.
static const char *const kHost = "live.verbi.services";
// diar_off: no speaker labels for now (their frames outgrow the socket library's 15 KB limit).
// Every event kind is reported: no events= filter.
static const char *const kPath = "/v1/transcribe?mode=diar_off";

// ---- Wi-Fi: the networks of keys/wifi.txt, in that order.
static const uint32_t kJoinTryMs = 12000;           // per network, before the next one is tried

// ---- Translation. The model is the fastest of the small ones that a bench of 86 caption lines found right
// on every line and most faithful, asked not to think first and routed to the lowest-latency provider.
static const char *const kTrModel = "deepseek/deepseek-v4.1-flash";
static const int kCtxN = 6;                         // earlier utterances that ride along as context
static const uint32_t kTrTimeoutMs = 8000;
static const uint32_t kTrStaleMs = 15000;           // a caption that waited longer than this is not translated
static const size_t kTextBytes = 420;               // longest caption carried, UTF-8 (Cyrillic: two bytes a letter)

// ---- Captions
static const size_t kMaxRows = 24;                  // pieces kept
static const bool kShowEvents = false;              // lines for music, singing and sounds: off for now (serial still logs them)

// ---- The button
static const size_t kKeepOnConnectBytes = kFrameBytes * 3;   // sound from before a connection opened is not sent, but for this
static const float kLangSureMin = 0.8f;              // Verbi's confidence in the detected language, to act on it
static const size_t kReadyBacklogBytes = kRate * 2 / 2;   // under half a second of unsent sound counts as caught up
static const uint32_t kHoldMs = 400;                // pressed longer than this is a hold, not a tap
