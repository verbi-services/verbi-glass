// The display, as the rest of the firmware sees it. To put the captions on another screen (an OLED, e-paper,
// a web page), write a class with these calls and return it from your board's display().
// display_serial.cpp is the smallest one there is; boards/tglass/display_prism.cpp is the glasses' prism.
// Every call comes from the loop, never from a task, so a display needs no locking.
#pragma once
#include <Arduino.h>

// One piece of the text on show.
struct Piece {
    int32_t id;         // rises with every new piece; a piece keeps its id when its text changes
    const char *text;   // UTF-8. With translation on, this is the translation
    bool speech;        // true: an utterance; its text runs on after the piece before it, with no line break.
                        // false: a sound or a note; a line of its own, in the colour `rgb`
    uint32_t rgb;
    uint32_t shownAt;   // speech: millis() when it came on show (the prism shows a new piece brighter for a while)
};

// What is on show now, oldest piece first. The view belongs to the caption model (captions.cpp) and stays
// alive and current: a display may keep the reference and read it again later, from service().
struct CaptionView {
    const Piece *pieces;
    size_t count;
    bool asHeard;       // the button is held: the texts are the words as heard, not their translation
};

enum class Scaling : uint8_t {
    Off,    // nothing to show
    On,     // Verbi is scaling up for this stream: captions come late until it is over (at most 30 s)
    Done,   // the scaling up just ended
};

struct Status {
    const char *lang;      // the caption language: "EN", "RU", "FR" or "as heard"
    bool translationOff;   // the translation key was refused or is out of credit; a tap on the button retries
    int batteryPct;        // -1: no reading
    Scaling scaling;
    bool ready;            // connected to Verbi, and the sound saved up while connecting has been sent: words
                           // spoken now are captioned on time. False from switch-on and after a lost connection.
};

class Display {
public:
    virtual ~Display() {}
    virtual bool begin() = 0;
    // The text changed: a piece came, went, or changed (a translation landed, an end mark arrived).
    virtual void captionsChanged(const CaptionView &view) = 0;
    virtual void statusChanged(const Status &status) = 0;
    // Every pass of the loop, a few hundred times a second: redraw, animate. Must not wait on anything.
    virtual void service(uint32_t now) = 0;
    // Optional: the display's own fields for the STATS line ("name=value name=value"). Returns the length written.
    virtual size_t stats(char *, size_t) { return 0; }
};
