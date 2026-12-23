#include "display_serial.h"

void SerialDisplay::captionsChanged(const CaptionView &view)
{
    if (view.asHeard) {   // the button is held: the whole text once, as heard
        if (!asHeard_) {
            String all;
            for (size_t i = 0; i < view.count; i++) {
                if (!view.pieces[i].speech) continue;
                if (all.length()) all += ' ';
                all += view.pieces[i].text;
            }
            Serial.printf(">> (as heard) %s\n", all.c_str());
        }
        asHeard_ = true;
        return;
    }
    asHeard_ = false;
    for (size_t i = 0; i < view.count; i++) {
        const Piece &p = view.pieces[i];
        int at = -1;
        for (int k = 0; k < kSeen; k++) {
            if (seenId_[k] == p.id) at = k;
        }
        if (at < 0) {
            if (p.id <= newest_) continue;   // printed long ago
            Serial.printf(">> %s\n", p.text);
            newest_ = p.id;
            at = p.id % kSeen;
            seenId_[at] = p.id;
            seenText_[at] = p.text;
        } else if (seenText_[at] != p.text) {
            const String now(p.text);
            if (now.startsWith(seenText_[at])) Serial.printf(">>+ %s\n", p.text + seenText_[at].length());
            else Serial.printf(">> %s\n", p.text);   // the piece changed altogether
            seenText_[at] = now;
        }
    }
}

void SerialDisplay::statusChanged(const Status &s)
{
    String line = String("== ") + s.lang;
    if (s.translationOff) line += ", translation off";
    if (s.scaling == Scaling::On) line += ", Verbi is scaling up";
    if (!s.ready) line += ", getting ready";
    if (line == status_) return;   // the battery alone does not make a line
    status_ = line;
    Serial.println(line);
}
