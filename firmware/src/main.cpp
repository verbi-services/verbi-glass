// Verbi captions on an ESP32-S3: a microphone in, live captions out.
//
// While switched on, the chip streams the microphone to Verbi (live.verbi.services) over a live socket, with
// no mute and no pause. Verbi sends back the words (captions) and what it hears besides speech (music,
// singing, and sounds such as a dog, a knock, laughter or running water). Each caption is translated on the
// way to the display. Only speech that comes back as words is billed, so a quiet room costs nothing.
//
//   capture.cpp     mic task (core 0): 20 ms blocks -> DC offset removed, gain added -> the audio ring
//   verbi.cpp       net task (core 0): Wi-Fi, the socket, 100 ms frames out of the ring, Verbi's replies
//   translate.cpp   translation task (core 0): one request per caption, over one kept-alive connection
//   captions.cpp    the text on show (loop, core 1)
//   main.cpp        this file: starts the parts, carries what the tasks report over to the loop, and runs
//                   the loop (the button, the status, the serial commands, the STATS line)
//
// Three parts are swappable, and a board (boards/<name>/) picks them:
//   mic.h       the microphone      mic_i2s.cpp: a PDM or a standard I2S microphone, by its pins
//   display.h   the display         boards/tglass/display_prism.cpp: the glasses' prism
//                                   display_serial.cpp: the serial port
//   board.h     the button, the battery, and which microphone and display this board has
//
// The loop never waits on the network, and only the loop touches the display.

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include "config.h"
#include "board.h"
#include "audio_ring.h"
#include "capture.h"
#include "verbi.h"
#include "translate.h"
#include "captions.h"

static AudioRing gRing;
static Display *gDisplay;
static Preferences gPrefs;
static Status gStatus = {"", false, -1, Scaling::Off, false};

// ---- From the tasks to the loop: a queue of small messages, applied to the caption model and the status
// by the loop.
enum UiKind : uint8_t { UI_CAPTION, UI_TRANSLATED, UI_MARK, UI_SOUND_OPEN, UI_SOUND_CLOSE, UI_SCALING,
                        UI_CONNECTED, UI_DISCONNECTED };
struct UiMsg {
    UiKind kind;
    bool flag;               // caption: a translation is on the way. scaling: it began
    int32_t id;              // the caption's number, or the sound's id
    float sec;               // sound close: its length (s)
    char text[kTextBytes];   // UTF-8
};
static QueueHandle_t gUi;

static void postUi(UiKind kind, int32_t id = 0, const char *text = "", bool flag = false, float sec = 0)
{
    UiMsg msg;
    msg.kind = kind;
    msg.flag = flag;
    msg.id = id;
    msg.sec = sec;
    strlcpy(msg.text, text, sizeof(msg.text));
    if (xQueueSend(gUi, &msg, 0) != pdTRUE) {
        Serial.println("UI queue full, message dropped");
    }
}

// ---- Net task side: what Verbi sends. A caption goes to translation first; the loop is told whether to
// show it now or to hold it until its translation lands.
static void onCaption(int32_t id, const char *text, float, float, const char *spoken)
{
    switch (translate::submit(id, text, spoken)) {
    case translate::AS_HEARD: postUi(UI_CAPTION, id, text, false); break;
    case translate::TRANSLATING: postUi(UI_CAPTION, id, text, true); break;
    case translate::NOT_SHOWN: break;
    }
}
static void onMark(int32_t id, const char *mark) { postUi(UI_MARK, id, mark); }
static void onSound(int id, const char *kind, bool open, float sec)
{
    if (open) postUi(UI_SOUND_OPEN, id, kind);
    else postUi(UI_SOUND_CLOSE, id, "", false, sec);
}
static void onScaling(bool on) { postUi(UI_SCALING, 0, "", on); }
static void onConnection(bool up) { postUi(up ? UI_CONNECTED : UI_DISCONNECTED); }

// ---- Translation task side.
static void onTranslated(int32_t id, const char *text) { postUi(UI_TRANSLATED, id, text); }

// ---- Loop side.
static void showStatus()
{
    const uint8_t lang = translate::lang();
    gStatus.lang = translate::langTag(lang);
    gStatus.translationOff = lang != LANG_HEARD && translate::paused();
    gDisplay->statusChanged(gStatus);
}

static void showScaling(Scaling to)
{
    gStatus.scaling = to;
    showStatus();
}

static void applyUi(const UiMsg &m)
{
    switch (m.kind) {
    case UI_CAPTION: captions::caption(m.id, m.text, m.flag); break;
    case UI_TRANSLATED: captions::translated(m.id, m.text); break;
    case UI_MARK: captions::mark(m.id, m.text); break;
    case UI_SOUND_OPEN: captions::soundOpened(m.id, m.text); break;
    case UI_SOUND_CLOSE: captions::soundClosed(m.id, m.sec); break;
    case UI_SCALING: showScaling(m.flag ? Scaling::On : Scaling::Done); break;
    case UI_CONNECTED:
    case UI_DISCONNECTED:
        showScaling(Scaling::Off);
        captions::connectionChanged();
        break;
    }
}

static void showBattery()   // about 40 ms on the glasses, so only every 30 s
{
    unsigned mv = 0;
    if (!board::battery(gStatus.batteryPct, mv)) return;
    showStatus();
    Serial.printf("BATT %u mV %d%%\n", mv, gStatus.batteryPct);
}

// A tap on the button moves to the next caption language; the choice survives a restart.
static void nextLang()
{
    if (!translate::available()) {   // the saved choice is left alone for a later build with a key
        Serial.println("LANG as heard only: this build has no translation key (keys/openrouter.key)");
        return;
    }
    translate::setLang((translate::lang() + 1) % LANG_COUNT);
    gPrefs.putUChar("lang", translate::lang());
    showStatus();
    Serial.printf("LANG %s\n", translate::langName(translate::lang()));
}

// Holding the button shows the words as heard instead of their translation, until it is let go.
static void showHeard(bool on)
{
    if (captions::asHeard() == on) return;
    captions::showAsHeard(on);
    Serial.printf("HEARD %s\n", on ? "on" : "off");
}

static void serialWait(uint32_t ms)   // a native USB serial port can wait for the computer, or not
{
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(ms);
#else
    (void)ms;
#endif
}

void setup()
{
    Serial.begin(115200);
    serialWait(board::logWaitMs());
    if (!board::begin()) {
        while (1) {
            Serial.println("ERR board not detected");
            delay(1000);
        }
    }
    gDisplay = &board::display();
    gDisplay->begin();
    captions::begin(*gDisplay);
    gUi = xQueueCreate(16, sizeof(UiMsg));

    const size_t ringBytes = (psramFound() ? kRingSec : kRingSecNoPsram) * kRate * 2;
    if (!gRing.begin(ringBytes) || !capture::begin(board::mic(), gRing)) {
        captions::note("mic init failed");
        Serial.println("ERR mic or audio buffer");
        while (1) {
            gDisplay->service(millis());
            delay(100);
        }
    }

    gPrefs.begin("verbi", false);
    translate::setLang(gPrefs.getUChar("lang", LANG_EN) % LANG_COUNT);
    translate::begin(onTranslated, verbi::live);
    verbi::begin(gRing, {onCaption, onMark, onSound, onScaling, onConnection});

    showStatus();
    showBattery();
    Serial.printf("READY board %s, mic %s, host %s, ring %u s, captions %s, model %s\n", board::name(), board::mic().name(),
                  kHost, (unsigned)(gRing.capacity() / (kRate * 2)), translate::langName(translate::lang()), translate::available() ? kTrModel : "none (no translation key)");
}

static void printStats(uint32_t loopMaxMs)
{
    const capture::Stats c = capture::takeStats();
    const verbi::Stats v = verbi::takeStats();
    const translate::Stats t = translate::stats();
    char extra[160] = "";
    gDisplay->stats(extra, sizeof(extra));
    Serial.printf("STATS lvl=%.1f peak=%d clip=%u ring=%u dropped=%u sent=%u fails=%u blocks=%u short=%u loopmax=%ums heap=%u"
                  " heap_largest=%u psram_free=%u psram_largest=%u rssi=%d slow=%u blocked_ms=%u rx=%u billed=%.1f"
                  " tr_ok=%u tr_fail=%u tr_skip=%u tr_last_ms=%u %s\n",
                  c.levelDb, c.peak, (unsigned)c.clipped, (unsigned)gRing.fill(), (unsigned)gRing.dropped(),
                  (unsigned)v.sentBytes, (unsigned)v.sendFails, (unsigned)c.blocks, (unsigned)c.shortReads,
                  (unsigned)loopMaxMs, (unsigned)ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)ESP.getFreePsram(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
                  (int)WiFi.RSSI(), (unsigned)v.slowSends, (unsigned)v.blockedMs, (unsigned)v.rx, v.billedSec,
                  (unsigned)t.ok, (unsigned)t.fail, (unsigned)t.skipped, (unsigned)t.lastMs, extra);
}

void loop()
{
    static uint32_t lastStats = 0, lastLoop = 0, loopMaxMs = 0;
    uint32_t now = millis();
    if (lastLoop && now - lastLoop > loopMaxMs) loopMaxMs = now - lastLoop;
    lastLoop = now;

    // Serial commands: 'r' records 8 s of exactly the streamed audio (tools/tap.py saves it); 's' / 'S' run
    // the scaling-up meter without Verbi scaling up (began / over).
    if (Serial.available()) {
        int c = Serial.read();
        if (c == 'r') Serial.println(capture::armTap() ? "TAP armed" : "TAP not available (it needs PSRAM, and one at a time)");
        if (c == 's') verbi::testFrame("{\"type\":\"stats\",\"scaling_up\":true}");
        if (c == 'S') verbi::testFrame("{\"type\":\"stats\"}");
    }
    if (capture::tapReady()) {
        serialWait(200);              // the dump must not be dropped; normal logging goes back to the board's way
        capture::writeTap(Serial);
        Serial.flush();
        serialWait(board::logWaitMs());
        lastLoop = millis();          // the dump's own time is not a stall of the stream
    }
    if (now - lastStats >= 5000) {
        lastStats = now;
        board::logDiag();
        printStats(loopMaxMs);
        loopMaxMs = 0;
    }

    // The button, polled with a short debounce.
    static uint32_t downAt = 0, changedAt = 0;
    static bool down = false, raw = false;
    bool r = board::buttonDown();
    if (r != raw) { raw = r; changedAt = now; }
    if (raw != down && now - changedAt >= 30) {   // debounced edge
        down = raw;
        if (down) {
            downAt = now;
        } else {
            uint32_t held = now - downAt;
            Serial.printf("BUTTON %ums\n", (unsigned)held);
            if (held < kHoldMs) nextLang();
            showHeard(false);
        }
    }
    if (down && now - downAt >= kHoldMs && translate::lang() != LANG_HEARD) showHeard(true);   // nothing to show in "as heard"

    static uint32_t lastBatt = 0;
    static bool wasPaused = false;
    if (now - lastBatt >= 30000) {
        lastBatt = now;
        showBattery();
    }
    if (translate::paused() != wasPaused) {
        wasPaused = translate::paused();
        showStatus();
    }

    // Ready: connected, and the sound saved up while connecting has been sent. It holds until the connection
    // drops, so a slow moment on the network does not bring the getting-ready sign back.
    const bool ready = verbi::live() && (gStatus.ready || gRing.fill() < kReadyBacklogBytes);
    if (ready != gStatus.ready) {
        gStatus.ready = ready;
        showStatus();
        Serial.printf("LINK %s\n", ready ? "ready" : "getting ready");
    }

    static UiMsg m;
    while (xQueueReceive(gUi, &m, 0) == pdTRUE) {
        applyUi(m);
    }

    gDisplay->service(now);
    delay(2);
}
