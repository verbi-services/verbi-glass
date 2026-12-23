#include "captions.h"
#include "config.h"
#include <deque>
#include <vector>

namespace {

struct Row {
    int32_t uid;      // the piece's id for the display
    int eventId;      // the sound this row is waiting to close, or -1; ids restart with each connection
    String kind;      // the kind of sound for sound rows, "" for speech and notes
    float total;      // sound rows: summed length of the sounds merged into the row so far (s)
    int32_t capId;    // speech: the caption's number (its translation finds it by this), else -1
    String heard;     // speech: the words as heard
    String tr;        // speech: the translation shown instead, once it came ("" = none)
    String line;      // sound rows and notes: the line as shown
    uint32_t rgb;     // sound rows and notes: its colour
    bool hidden;      // speech still waiting for its translation: not on show yet
    uint32_t shownAt; // speech: when it came on show (millis)
    String mark;      // speech: the punctuation that ends it, once Verbi sent it ("" = none, or not yet)
};

std::deque<Row> gRows;
std::vector<Piece> gPieces;
CaptionView gView = {nullptr, 0, false};
Display *gDisplay = nullptr;
bool gAsHeard = false;
int32_t gUid = 0;

// Every change ends here: the view is built again (its texts point into the rows) and the display is told.
void changed()
{
    gPieces.clear();
    for (const Row &r : gRows) {
        if (r.hidden) continue;
        const bool speech = r.capId >= 0;
        const String &text = !speech ? r.line : (gAsHeard || !r.tr.length()) ? r.heard : r.tr;
        gPieces.push_back({r.uid, text.c_str(), speech, r.rgb, r.shownAt});
    }
    gView.pieces = gPieces.data();
    gView.count = gPieces.size();
    gView.asHeard = gAsHeard;
    gDisplay->captionsChanged(gView);
}

Row &addRow(const String &line, uint32_t rgb = 0, int eventId = -1, const String &kind = "", int32_t capId = -1)
{
    gRows.push_back({++gUid, eventId, kind, 0.0f, capId, String(""), String(""), line, rgb, false, 0, String("")});
    while (gRows.size() > kMaxRows) gRows.pop_front();
    return gRows.back();
}

void comesOnShow(Row &r)
{
    r.hidden = false;
    r.shownAt = millis();
}

uint32_t kindColor(const String &kind)
{
    if (kind == "music" || kind == "vocals") return 0x40c0ff;
    return 0xffb000;   // the everyday sounds
}

// "\u266a …" while music plays, "\u266a 12.3s" once it ends; sounds by their Verbi name, vocals as singing.
// A run of same-kind sounds shares one row: "typing \u2026" while the first is open, "typing 3.4s+" while
// a later one is, "typing 3.4s" once all have closed (the summed length).
String soundRow(const String &kind, float total, bool open)
{
    String name = kind == "music" ? String("\xE2\x99\xAA") : kind == "vocals" ? String("singing") : kind;
    String len = !open ? String(total, 1) + "s" : total > 0 ? String(total, 1) + "s+" : String("\xE2\x80\xA6");
    return name + " " + len;
}

// A caption is translated as it arrives, without its end mark, and the translator writes no punctuation after
// words that came with none: so the mark goes onto the translation too, unless the translation ends in
// punctuation of its own.
void withMark(String &tr, const String &mark)
{
    if (!mark.length() || !tr.length()) return;
    const char last = tr[tr.length() - 1];
    if (strchr(".,!?:;", last) || tr.endsWith("\xE2\x80\xA6")) return;   // the last one: an ellipsis
    tr += mark;
}

}   // namespace

namespace captions {

void begin(Display &display) { gDisplay = &display; }

void caption(int32_t id, const char *text, bool waitsForTranslation)
{
    Row &r = addRow("", 0, -1, "", id);
    r.heard = text;
    r.hidden = true;
    if (!waitsForTranslation) comesOnShow(r);   // with a translation to come, nothing shows until it lands
    changed();
}

void translated(int32_t id, const char *text)
{
    for (auto it = gRows.begin(); it != gRows.end(); ++it) {
        if (it->capId != id) continue;
        it->tr = text;
        if (!it->tr.length()) {
            gRows.erase(it);
        } else {
            withMark(it->tr, it->mark);   // the end mark came while the translation was on the way
            comesOnShow(*it);
        }
        changed();
        break;
    }
}

void mark(int32_t id, const char *mark)
{
    for (Row &r : gRows) {
        if (r.capId != id) continue;
        r.mark = mark;
        r.heard += r.mark;
        if (r.tr.length()) withMark(r.tr, r.mark);
        if (!r.hidden) changed();   // no new piece: the same piece, with its mark
        break;
    }
}

void soundOpened(int id, const char *kindText)
{
    if (!kShowEvents) return;
    String kind(kindText);
    if (kind == "speech") return;   // speech shows as its words
    if (!gRows.empty() && gRows.back().kind == kind) {   // the same sound again, nothing between: one row
        Row &r = gRows.back();
        r.eventId = id;
        r.line = soundRow(kind, r.total, true);
    } else {
        addRow(soundRow(kind, 0, true), kindColor(kind), id, kind);
    }
    changed();
}

void soundClosed(int id, float durationSec)
{
    for (Row &r : gRows) {
        if (r.eventId != id) continue;
        r.total += durationSec;
        r.eventId = -1;
        r.line = soundRow(r.kind, r.total, false);
        changed();
        break;
    }
}

void connectionChanged()
{
    for (Row &r : gRows) {
        if (r.eventId >= 0 && r.total > 0) r.line = soundRow(r.kind, r.total, false);   // left open: show what was known
        r.eventId = -1;
    }
    changed();
}

void note(const char *text)
{
    addRow(text, 0x808080);
    changed();
}

void showAsHeard(bool on)
{
    if (gAsHeard == on) return;
    gAsHeard = on;
    changed();
}

bool asHeard() { return gAsHeard; }

}   // namespace captions
