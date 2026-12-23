#include "verbi.h"
#include "config.h"
#include "secrets.h"
#include "wifi_nets.h"
#include "root_ca.h"
#include <WebSocketsClient.h>
#include <ArduinoJson.h>

namespace {

// Open-ended WAV header (both sizes 0xFFFFFFFF): 16 kHz, mono, 16-bit. Sent once per connection.
const uint8_t kWavHeader[44] = {
    'R', 'I', 'F', 'F', 0xff, 0xff, 0xff, 0xff, 'W', 'A', 'V', 'E',
    'f', 'm', 't', ' ', 0x10, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00,
    0x80, 0x3e, 0x00, 0x00, 0x00, 0x7d, 0x00, 0x00, 0x02, 0x00, 0x10, 0x00,
    'd', 'a', 't', 'a', 0xff, 0xff, 0xff, 0xff};

WebSocketsClient gWs;
AudioRing *gRing;
verbi::Handlers gH;
uint8_t gFrame[kFrameBytes];

volatile bool gLive = false;          // socket open and the start frame sent
volatile uint32_t gSentBytes = 0;     // audio sent since boot
volatile float gBilledBefore = 0;     // billed speech of earlier connections
volatile float gBilledNow = 0;        // billed speech of the current connection
volatile uint32_t gSendFails = 0;
volatile uint32_t gSlowSends = 0, gBlockedMs = 0, gFramesRx = 0;   // per STATS interval
bool gScaling = false;                // Verbi said it is scaling up for this stream
int32_t gCapSeq = 0;                  // numbers the captions, so a translation or an end mark finds its caption
int32_t gLastCap = -1;                // this connection's newest caption; its end mark may still come

void handleEvent(JsonDocument &doc)
{
    int id = doc["id"] | -1;
    const char *kind = doc["kind"] | "";
    const char *edge = doc["edge"] | "";
    float t = doc["t"] | 0.0f;
    if (!strcmp(edge, "open")) {
        Serial.printf("EVENT open %s id=%d t=%.1f\n", kind, id, t);
        gH.sound(id, kind, true, 0);
    } else if (!strcmp(edge, "close")) {
        float dur = doc["duration_sec"] | 0.0f;
        Serial.printf("EVENT close %s id=%d t=%.1f dur=%.1f\n", kind, id, t, dur);
        gH.sound(id, kind, false, dur);
    }
}

void handleFrame(const uint8_t *payload, size_t len)
{
    // Sized with room to spare: a filter that overflows silently drops the fields added last
    // (it once lost "t" and "duration_sec", and every event read as 0.0 s).
    StaticJsonDocument<512> filter;
    filter["type"] = true;
    filter["segments"][0]["text"] = true;
    filter["segments"][0]["start"] = true;
    filter["segments"][0]["end"] = true;
    filter["segments"][0]["detected_language"] = true;
    filter["segments"][0]["detected_language_confidence"] = true;
    filter["billed_speech_sec_total"] = true;
    filter["error_code"] = true;
    filter["error_message"] = true;
    filter["id"] = true;
    filter["kind"] = true;
    filter["edge"] = true;
    filter["t"] = true;
    filter["duration_sec"] = true;
    filter["scaling_up"] = true;
    filter["mark_before"] = true;
    if (filter.overflowed()) {
        Serial.println("ERR frame filter overflowed: enlarge it");
    }
    DynamicJsonDocument doc(4096);
    DeserializationError err = deserializeJson(doc, payload, len, DeserializationOption::Filter(filter));
    if (err) {
        Serial.printf("frame not parsed (%u bytes): %s\n", (unsigned)len, err.c_str());
        return;
    }
    const char *type = doc["type"] | "";
    if (!strcmp(type, "transcript") || !strcmp(type, "final")) {
        // The end mark of the caption before: it comes ahead of this frame's captions, often in a frame of its own.
        const char *mark = doc["mark_before"] | "";
        if (*mark && gLastCap >= 0) {
            Serial.printf("MARK [%d] %s\n", (int)gLastCap, mark);
            gH.mark(gLastCap, mark);
        }
        for (JsonObject seg : doc["segments"].as<JsonArray>()) {
            const char *text = seg["text"] | "";
            if (!*text) continue;
            int nonAscii = 0;
            String hex;
            for (const char *c = text; *c; c++) {
                if ((uint8_t)*c >= 0x80) {
                    nonAscii++;
                    if (hex.length() < 60) hex += String((uint8_t)*c, HEX) + " ";
                }
            }
            const float start = seg["start"] | 0.0f, end = seg["end"] | 0.0f;
            Serial.printf("CAPTION [%.2f-%.2f] %s\n", start, end, text);
            if (nonAscii) Serial.printf("NONASCII %d bytes: %s\n", nonAscii, hex.c_str());
            gLastCap = ++gCapSeq;
            // The language Verbi detected for it, when it says so and is sure enough ("en", "fr", ...).
            const char *spoken = seg["detected_language"] | "";
            if ((seg["detected_language_confidence"] | 0.0f) < kLangSureMin) spoken = "";
            gH.caption(gLastCap, text, start, end, spoken);
        }
        if (doc.containsKey("billed_speech_sec_total")) {
            gBilledNow = doc["billed_speech_sec_total"];
        }
    } else if (!strcmp(type, "event")) {
        handleEvent(doc);
    } else if (!strcmp(type, "stats")) {
        // Verbi sends a stats frame with scaling_up as soon as it starts scaling up for this stream (text comes
        // late, up to 30 s), and one without it as soon as that is over.
        bool scaling = doc["scaling_up"] | false;
        if (scaling != gScaling) {
            gScaling = scaling;
            Serial.printf("VERBI scaling up %s\n", scaling ? "began" : "over");
            gH.scaling(scaling);
        }
    } else if (!strcmp(type, "error")) {
        const char *code = doc["error_code"] | "error";
        Serial.printf("VERBI ERROR %s: %s\n", code, (const char *)(doc["error_message"] | ""));
    }
}

void onSocket(WStype_t type, uint8_t *payload, size_t len)
{
    switch (type) {
    case WStype_CONNECTED:
        gWs.sendTXT(String("{\"type\":\"start\",\"api_key\":\"") + VERBI_KEY + "\"}");
        gWs.sendBIN(kWavHeader, sizeof(kWavHeader));
        // What the microphone heard while there was no connection is old by now: sending it would put every
        // caption that far behind until it had all gone out. Start from the present instead.
        {
            const size_t before = gRing->fill();
            gRing->keepNewest(kKeepOnConnectBytes);
            Serial.printf("SOCKET open, %.1f s of earlier sound not sent\n", (before - gRing->fill()) / (float)(kRate * 2));
        }
        gLive = true;
        gScaling = false;
        gLastCap = -1;   // a new request: no mark of the one before will come
        gH.connection(true);
        break;
    case WStype_DISCONNECTED:
        if (gLive) {
            gBilledBefore += gBilledNow;
            gBilledNow = 0;
            Serial.println("SOCKET closed");
            gH.connection(false);   // once per lost connection, not per failed retry
        }
        gLive = false;
        break;
    case WStype_TEXT:
        gFramesRx++;
        handleFrame(payload, len);
        break;
    case WStype_ERROR:
        Serial.println("SOCKET error");
        break;
    default:
        break;
    }
}

void netTask(void *)
{
    bool begun = false;
    for (;;) {
        if (!wifinets::service()) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (!begun) {
            gWs.beginSslWithCA(kHost, 443, kPath, kRootCA, "");
            begun = true;
        }
        gWs.loop();
        // A few frames per pass, so incoming frames are read between them while a backlog drains.
        int sent = 0;
        while (sent < 5 && gLive && gRing->read(gFrame, kFrameBytes)) {
            uint32_t t0 = millis();
            bool ok = gWs.sendBIN(gFrame, kFrameBytes);
            uint32_t took = millis() - t0;
            if (!ok) gSendFails++;
            if (took > 300) {
                gSlowSends++;
                gBlockedMs += took;
                Serial.printf("SLOWSEND ms=%u ok=%d ring=%u dropped=%u\n", (unsigned)took, ok, (unsigned)gRing->fill(),
                              (unsigned)gRing->dropped());
            }
            gSentBytes += kFrameBytes;
            sent++;
        }
        if (sent == 0) vTaskDelay(pdMS_TO_TICKS(5));
    }
}

}   // namespace

namespace verbi {

void begin(AudioRing &ring, const Handlers &handlers)
{
    gRing = &ring;
    gH = handlers;
    wifinets::begin();
    gWs.onEvent(onSocket);
    gWs.setReconnectInterval(3000);
    xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 5, nullptr, 0);
}

bool live() { return gLive; }

Stats takeStats()
{
    Stats s = {gSentBytes, gSendFails, gSlowSends, gBlockedMs, gFramesRx, gBilledBefore + gBilledNow};
    gSlowSends = 0;
    gBlockedMs = 0;
    gFramesRx = 0;
    return s;
}

void testFrame(const char *json) { handleFrame((const uint8_t *)json, strlen(json)); }

}   // namespace verbi
