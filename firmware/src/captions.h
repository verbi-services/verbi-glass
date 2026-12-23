// The caption model (loop side): what text is on show, whatever shows it.
// Speech pieces follow one another as one flowing text; a piece that waits for its translation is not on
// show until the translation lands. A sound (music as a note, singing, each everyday sound) gets a line of
// its own, with its length once it ends. Every change is handed to the display as a CaptionView.
// Nothing else goes into the text: no connection, Wi-Fi, language or error notes (serial has them).
#pragma once
#include "display.h"

namespace captions {
void begin(Display &display);

void caption(int32_t id, const char *text, bool waitsForTranslation);
void translated(int32_t id, const char *text);   // "" = no translation came: the caption is not shown at all
void mark(int32_t id, const char *mark);         // the punctuation that ends caption `id`, sent after it
void soundOpened(int id, const char *kind);
void soundClosed(int id, float durationSec);
void connectionChanged();                        // a new connection numbers its sounds from 1 again
void note(const char *text);                     // only for a fault that stops the device before any caption

void showAsHeard(bool on);                       // the words as heard instead of their translation
bool asHeard();
}
