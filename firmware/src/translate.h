// The translation task (core 0): one request per caption, straight from the chip to OpenRouter (or to
// relay/ when keys/relay.txt names it), over one kept-alive TLS connection.
// With a language chosen, a caption shows only once its translation has come, and only as the translation.
// A caption whose translation fails is not shown.
#pragma once
#include <Arduino.h>

enum Lang : uint8_t { LANG_EN, LANG_RU, LANG_FR, LANG_HEARD, LANG_COUNT };   // the button's order

namespace translate {

const char *langName(uint8_t lang);   // "English" ... "as heard"
const char *langTag(uint8_t lang);    // "EN" ... "as heard"

// `done` is called on the translation task once per caption that submit() answered TRANSLATING: with the
// translation, or with "" when none came. `streamLive` says whether the Verbi socket is open (the
// connection here is opened only then, so the two TLS handshakes never run at once).
void begin(void (*done)(int32_t id, const char *text), bool (*streamLive)());

bool available();             // false: built without a translation key, so captions are always as heard
uint8_t lang();
void setLang(uint8_t lang);   // also lets a refused key try again
bool paused();                // the key was refused or is out of credit

enum Submit {
    AS_HEARD,      // no translation wanted: show the caption now, as heard
    TRANSLATING,   // show nothing yet; done() will come
    NOT_SHOWN,     // translation is behind: this caption is dropped
};
// Every caption goes through here (as-heard ones too: they are context for the next). Any task.
// `spoken`: the language Verbi detected for the caption ("en", ...) or "". A caption already in the chosen
// language is not translated: it is shown at once, exactly as Verbi sent it.
Submit submit(int32_t id, const char *text, const char *spoken);

struct Stats { uint32_t ok, fail, skipped, lastMs; };
Stats stats();

}   // namespace translate
