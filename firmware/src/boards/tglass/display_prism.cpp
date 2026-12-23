// The prism of the T-Glass V2, drawn with LVGL. The visible window is 119 x 112 pixels.
// The captions show as one flowing text, the way live-transcript pages do: each new piece continues on the
// same line right after the one before it, with no line break between pieces, so the eye carries on from the
// last word it read. The text is bottom-aligned; what no longer fits runs off the top of the box, fading out
// under the status line. The text is a little darker than white; each new piece appears white and settles to
// the text's brightness over a few seconds, on its own clock whatever comes after it, so the eye finds where
// the new words begin. The status line carries the language, "off" when translation is refused, the
// scaling-up meter and the battery.
#include "../../display.h"
#include "tglass.h"
#include "prism_mirror.h"
#include <LV_Helper.h>
#include <esp_heap_caps.h>
#include <vector>

// Font (fonts/, made by tools/fontgen/make_fonts.sh from DejaVu Sans): 10 px with accented Latin, Greek,
// Cyrillic, typographic punctuation and music notes. LVGL's built-in fonts are English-only.
LV_FONT_DECLARE(caption_font_10);

static const int kViewW = 126;             // visible part of the prism (LilyGO's figure)
static const int kViewH = 126;
static const uint8_t kTextLevel = 0xB0;    // brightness of the caption text at rest (white is 0xFF)
static const uint32_t kNewFadeMs = 3000;   // a new piece appears white and settles to that over this long
static const int kTopFadePx = 12;          // the text fades out over this many rows under the status line
static const size_t kFlowBytes = 600;      // text drawn: the newest pieces up to about this much (the prism
                                           // shows about 110 letters; Cyrillic is 2 bytes a letter)

static const CaptionView *gView = nullptr; // what is on show (the caption model's; read again while a piece fades)
static lv_obj_t *gWin;    // the window the prism shows
static lv_obj_t *gBox;
static lv_obj_t *gFlow;   // the one label that holds the flowing text
static lv_coord_t gFlowW = 0;     // its width, for breaking the lines
static bool gFading = false;      // a new piece is still settling: the text is drawn again as it does
static uint32_t gFadeUntil = 0;
static lv_obj_t *gStatus;   // top line of the window: caption language (left), battery (right)
static lv_obj_t *gBatt;
// Verbi scaling up: the meter of Verbi's live demo page, in the status line left of the battery.
enum ScaleState : uint8_t { SCALE_OFF, SCALE_ON, SCALE_DONE };
static ScaleState gScale = SCALE_OFF;
static uint32_t gScaleAt = 0;         // when the state began
static lv_obj_t *gScaleBox;           // holds the three bars
static lv_obj_t *gScaleBar[3];
static lv_timer_t *gScaleTimer;
// Getting ready (from switch-on, and after a lost connection): a dot in the status line, left of the battery
// and of the meter. It blinks amber until words spoken now would be captioned on time, then ends as the meter does.
enum DotState : uint8_t { DOT_OFF, DOT_WAIT, DOT_DONE };
static DotState gDotState = DOT_OFF;
static uint32_t gDotAt = 0;
static lv_obj_t *gDot;
static lv_timer_t *gDotTimer;
static int gBattPct = -1;            // the last battery reading, -1 before the first

// When the display driver reports a failed transfer, note how much DMA-capable memory there was at that
// moment (largest single block, and total). Wraps the system log.
static volatile uint32_t gSpiFails = 0;
static volatile size_t gSpiFailLargestDma = 0, gSpiFailFreeDma = 0;
static vprintf_like_t gOrigVprintf = nullptr;

static int logHook(const char *fmt, va_list args)
{
    if (strstr(fmt, "color failed")) {
        gSpiFails++;
        gSpiFailLargestDma = heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
        gSpiFailFreeDma = heap_caps_get_free_size(MALLOC_CAP_DMA);
    }
    return gOrigVprintf(fmt, args);
}

void prismWatchDriverLog() { gOrigVprintf = esp_log_set_vprintf(logHook); }

// Draw the text again from the newest pieces. The label's colour markup ("#rrggbb text#") does not carry over
// a line break, so the lines are broken here, the way the label would break them, and every line names the
// colour of each piece on it.
static void renderFlow()
{
    if (!gView) return;
    struct Seg { size_t end; uint32_t rgb; };
    const uint32_t now = millis();
    size_t first = gView->count, bytes = 0;
    while (first > 0 && bytes < kFlowBytes) bytes += strlen(gView->pieces[--first].text);
    String t;
    t.reserve(bytes + gView->count + 8);
    std::vector<Seg> segs;
    for (size_t i = first; i < gView->count; i++) {
        const Piece &pc = gView->pieces[i];
        if (pc.speech) {   // carries on where the piece before it stopped
            if (t.length() && !t.endsWith("\n")) t += ' ';
            t += pc.text;
            const uint32_t age = now - pc.shownAt;
            const uint32_t lvl = age >= kNewFadeMs ? kTextLevel : 255 - (255 - kTextLevel) * age / kNewFadeMs;
            segs.push_back({t.length(), gView->asHeard ? 0xa0d0ffu : (lvl << 16 | lvl << 8 | lvl)});
        } else {           // a sound or a note: a line of its own
            if (t.length() && !t.endsWith("\n")) t += '\n';
            t += pc.text;
            segs.push_back({t.length(), pc.rgb});
            t += '\n';
        }
    }
    t.replace('#', ' ');   // '#' is the label's colour-markup character
    const lv_font_t *font = lv_obj_get_style_text_font(gFlow, 0);
    const lv_coord_t space = lv_obj_get_style_text_letter_space(gFlow, 0);
    const char *p = t.c_str();
    const size_t len = t.length();
    String out;
    out.reserve(len + len / 4 + 64);
    size_t pos = 0, si = 0;
    bool firstLine = true;
    while (pos < len) {
        // A line broken by width right after punctuation leaves the space for the next line: not shown, not measured.
        if (pos && p[pos - 1] != '\n') while (pos < len && p[pos] == ' ') pos++;
        if (pos >= len) break;
        const uint32_t n = _lv_txt_get_next_line(p + pos, font, space, gFlowW, nullptr, LV_TEXT_FLAG_NONE);
        if (!n) break;
        size_t end = pos + n;   // the line's text, without the break or the space it was broken at
        while (end > pos && (p[end - 1] == '\n' || p[end - 1] == '\r' || p[end - 1] == ' ')) end--;
        if (!firstLine) out += '\n';
        firstLine = false;
        size_t a = pos;
        while (a < end) {
            while (si < segs.size() && segs[si].end <= a) si++;
            const uint32_t rgb = si < segs.size() ? segs[si].rgb : 0xffffffu;
            size_t b = si < segs.size() ? min(end, segs[si].end) : end;
            for (size_t sj = si + 1; b < end && sj < segs.size() && segs[sj].rgb == rgb; sj++) b = min(end, segs[sj].end);
            char open[10];
            snprintf(open, sizeof(open), "#%06x ", (unsigned)(rgb & 0xffffff));
            out += open;
            out += t.substring(a, b);
            out += '#';
            a = b;
        }
        pos += n;
    }
    lv_label_set_text(gFlow, out.c_str());
}

// While a new piece is settling the text is drawn again several times a second.
static void fadeTick(lv_timer_t *)
{
    if (!gFading) return;
    if ((int32_t)(millis() - gFadeUntil) >= 0) gFading = false;   // this drawing is the last: all at rest
    renderFlow();
}

// The live demo's meter (site/live-demo.css, #live-scale): three amber bars fill one after another, left to
// right, in a 1.5 s cycle. Each waits dim at the height of the bar before it (the first at 2 px), grows to
// its own as it lights up, stays lit until 88 % of the cycle, then all fade at full height and drop back.
// When the scaling up is over all three stand lit in green for 2 s, fade for 0.7 s, and go.
static const uint8_t kScaleFull[3] = {5, 8, 12}, kScaleWait[3] = {2, 5, 8};
static const float kScaleStart[3] = {0.0f, 0.30f, 0.60f};   // where in the cycle each bar starts to light up
static const uint8_t kScaleDim = 56;                        // opacity .22

// The right end of the status line, from the right: the battery, the scaling-up meter, the getting-ready dot.
static void layoutRight()
{
    lv_obj_update_layout(gBatt);   // the label's width, before anything is put beside it
    lv_obj_align_to(gScaleBox, gBatt, LV_ALIGN_OUT_LEFT_MID, -3, 0);
    const bool meter = !lv_obj_has_flag(gScaleBox, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align_to(gDot, meter ? gScaleBox : gBatt, LV_ALIGN_OUT_LEFT_MID, -3, 0);
}

static void scaleTick(lv_timer_t *)
{
    const uint32_t el = millis() - gScaleAt;
    if (gScale == SCALE_ON) {
        const float p = (el % 1500) / 1500.0f;
        for (int i = 0; i < 3; i++) {
            const float rise = constrain((p - kScaleStart[i]) / 0.15f, 0.0f, 1.0f);
            const float fade = p <= 0.88f ? 0.0f : (p - 0.88f) / 0.12f;
            const float lit = p <= 0.88f ? rise : 1.0f - fade;
            lv_obj_set_height(gScaleBar[i], kScaleWait[i] + (int)lroundf(rise * (kScaleFull[i] - kScaleWait[i])));
            lv_obj_set_style_bg_color(gScaleBar[i], lv_color_make(0xff, 0xb3, 0x00), 0);
            lv_obj_set_style_bg_opa(gScaleBar[i], kScaleDim + (int)lroundf(lit * (255 - kScaleDim)), 0);
        }
    } else if (gScale == SCALE_DONE && el < 2700) {
        for (int i = 0; i < 3; i++) {
            lv_obj_set_height(gScaleBar[i], kScaleFull[i]);
            lv_obj_set_style_bg_color(gScaleBar[i], lv_color_make(0x34, 0xc7, 0x59), 0);
            lv_obj_set_style_bg_opa(gScaleBar[i], el < 2000 ? 255 : (int)lroundf(255 * (2700 - el) / 700.0f), 0);
        }
    } else {
        gScale = SCALE_OFF;
        lv_obj_add_flag(gScaleBox, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(gScaleTimer);
        layoutRight();
    }
}

// Amber, full for half a second and dim for half a second; when ready, green for 2 s, fading for 0.7 s, gone.
static void dotTick(lv_timer_t *)
{
    const uint32_t el = millis() - gDotAt;
    if (gDotState == DOT_WAIT) {
        lv_obj_set_style_bg_color(gDot, lv_color_make(0xff, 0xb3, 0x00), 0);
        lv_obj_set_style_bg_opa(gDot, el % 1000 < 500 ? 255 : kScaleDim, 0);
    } else if (gDotState == DOT_DONE && el < 2700) {
        lv_obj_set_style_bg_color(gDot, lv_color_make(0x34, 0xc7, 0x59), 0);
        lv_obj_set_style_bg_opa(gDot, el < 2000 ? 255 : (int)lroundf(255 * (2700 - el) / 700.0f), 0);
    } else {
        gDotState = DOT_OFF;
        lv_obj_add_flag(gDot, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(gDotTimer);
    }
}

static void setupScreen()
{
    // A 1 px frame along the whole panel's edges, and a differently coloured one around our content
    // window, so the real picture can be told from the prism's reflections of it.
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_border_width(scr, 1, 0);
    lv_obj_set_style_border_color(scr, lv_color_make(0x80, 0x80, 0x80), 0);
    lv_obj_set_style_border_opa(scr, LV_OPA_COVER, 0);

    lv_obj_t *win = gWin = lv_obj_create(scr);
    lv_obj_set_style_bg_color(win, lv_color_black(), 0);
    lv_obj_set_style_radius(win, 0, 0);
    lv_obj_set_style_border_width(win, 1, 0);
    lv_obj_set_style_border_color(win, lv_color_make(0x00, 0xa0, 0x60), 0);
    lv_obj_set_style_pad_all(win, 2, 0);
    lv_obj_clear_flag(win, LV_OBJ_FLAG_SCROLLABLE);
    // The prism hides the window's rightmost and bottom edge (found by looking through it): trim half a
    // line of text off the right and a whole line off the bottom, keeping the top-left corner in place.
    const int trimRight = caption_font_10.line_height / 2;
    const int trimBottom = caption_font_10.line_height;
    const int w = kViewW - trimRight, h = kViewH - trimBottom;
    lv_obj_set_size(win, w, h);
    lv_obj_align(win, LV_ALIGN_BOTTOM_LEFT, 0, -trimBottom);

    // Status line at the top: the caption language on the left, the battery on the right.
    const int statusH = caption_font_10.line_height;
    gStatus = lv_label_create(win);
    lv_obj_set_style_text_font(gStatus, &caption_font_10, 0);
    lv_obj_set_style_text_color(gStatus, lv_color_make(0x00, 0xc0, 0x80), 0);
    lv_label_set_recolor(gStatus, true);
    lv_obj_align(gStatus, LV_ALIGN_TOP_LEFT, 0, 0);
    gBatt = lv_label_create(win);
    lv_obj_set_style_text_font(gBatt, &caption_font_10, 0);
    lv_obj_set_style_text_color(gBatt, lv_color_make(0x00, 0xc0, 0x80), 0);
    lv_label_set_recolor(gBatt, true);
    lv_label_set_text(gBatt, "");
    lv_obj_align(gBatt, LV_ALIGN_TOP_RIGHT, 0, 0);
    gScaleBox = lv_obj_create(win);   // the scaling-up meter: three bars, 3 px wide, 2 px apart, 5 / 8 / 12 px tall
    lv_obj_remove_style_all(gScaleBox);
    lv_obj_set_size(gScaleBox, 13, 12);
    for (int i = 0; i < 3; i++) {
        gScaleBar[i] = lv_obj_create(gScaleBox);
        lv_obj_remove_style_all(gScaleBar[i]);
        lv_obj_set_size(gScaleBar[i], 3, kScaleFull[i]);
        lv_obj_set_style_radius(gScaleBar[i], 1, 0);
        lv_obj_align(gScaleBar[i], LV_ALIGN_BOTTOM_LEFT, i * 5, 0);
    }
    lv_obj_add_flag(gScaleBox, LV_OBJ_FLAG_HIDDEN);
    gScaleTimer = lv_timer_create(scaleTick, 100, nullptr);
    lv_timer_pause(gScaleTimer);
    gDot = lv_obj_create(win);   // the getting-ready dot, 6 px across
    lv_obj_remove_style_all(gDot);
    lv_obj_set_size(gDot, 6, 6);
    lv_obj_set_style_radius(gDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(gDot, LV_OBJ_FLAG_HIDDEN);
    gDotTimer = lv_timer_create(dotTick, 100, nullptr);
    lv_timer_pause(gDotTimer);

    // The caption text, bottom-aligned; the box clips what runs off its top.
    gBox = lv_obj_create(win);
    lv_obj_t *box = gBox;
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, w - 6, h - 6 - statusH - 1);   // inside the border and padding, under the status line
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(box, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    lv_obj_set_style_text_color(box, lv_color_white(), 0);
    lv_obj_set_style_text_font(box, &caption_font_10, 0);
    lv_obj_set_layout(box, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);   // the newest words at the bottom

    gFlow = lv_label_create(box);
    lv_label_set_recolor(gFlow, true);
    // The label breaks no lines of its own (renderFlow breaks them): a second breaking by the label can differ
    // by a hair (a line that fills the width to the pixel and ends in punctuation) and then the colour marks
    // of every line after it show as text.
    lv_label_set_long_mode(gFlow, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(gFlow, LV_SIZE_CONTENT);
    lv_label_set_text(gFlow, "");
    lv_obj_update_layout(box);
    gFlowW = lv_obj_get_content_width(box);
    lv_timer_create(fadeTick, 150, nullptr);

    // The top of the text fades out under the status line: one-pixel black strips over it, solid at the top
    // and clearer row by row.
    for (int y = 0; y < kTopFadePx; y++) {
        lv_obj_t *strip = lv_obj_create(box);
        lv_obj_remove_style_all(strip);
        lv_obj_add_flag(strip, LV_OBJ_FLAG_FLOATING);   // not a part of the box's layout
        lv_obj_set_size(strip, LV_PCT(100), 1);
        lv_obj_set_pos(strip, 0, y);
        lv_obj_set_style_bg_color(strip, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(strip, 255 - 255 * y / kTopFadePx, 0);
    }
}

static void drawStatus(const Status &s)
{
    String t = s.lang;
    if (s.translationOff) t += " #ff4040 off#";
    lv_label_set_text(gStatus, t.c_str());
}

static void drawBattery()
{
    String t = gBattPct < 0 ? String("") : (gBattPct <= 20 ? String("#ff4040 ") : String("")) + String(gBattPct) + "%" + (gBattPct <= 20 ? "#" : "");
    lv_label_set_text(gBatt, t.c_str());
    layoutRight();
}

static void showScaling(ScaleState to)   // SCALE_DONE only ends a build-up; SCALE_OFF clears at once
{
    if (to == gScale || (to == SCALE_DONE && gScale != SCALE_ON)) return;
    gScale = to;
    gScaleAt = millis();
    if (to == SCALE_OFF) {
        lv_obj_add_flag(gScaleBox, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(gScaleTimer);
        layoutRight();
        return;
    }
    lv_obj_clear_flag(gScaleBox, LV_OBJ_FLAG_HIDDEN);
    lv_timer_resume(gScaleTimer);
    scaleTick(nullptr);
    layoutRight();
}

static void showReady(bool ready)   // "ready" only ends a wait; "not ready" starts one
{
    if (ready ? gDotState != DOT_WAIT : gDotState == DOT_WAIT) return;
    gDotState = ready ? DOT_DONE : DOT_WAIT;
    gDotAt = millis();
    lv_obj_clear_flag(gDot, LV_OBJ_FLAG_HIDDEN);
    lv_timer_resume(gDotTimer);
    dotTick(nullptr);
    layoutRight();
}

class PrismDisplay : public Display {
public:
    bool begin() override
    {
        glass.setRotation(0);
        glass.setBrightness(200);
        beginLvglHelper(glass);
        setupScreen();
        mirror::begin(gWin);
        return true;
    }

    void captionsChanged(const CaptionView &view) override
    {
        gView = &view;
        // A piece that came on show less than kNewFadeMs ago is still settling: keep drawing until it has.
        const uint32_t now = millis();
        for (size_t i = 0; i < view.count; i++) {
            const Piece &pc = view.pieces[i];
            if (!pc.speech || now - pc.shownAt >= kNewFadeMs) continue;
            if (!gFading || (int32_t)(pc.shownAt + kNewFadeMs - gFadeUntil) > 0) gFadeUntil = pc.shownAt + kNewFadeMs;
            gFading = true;
        }
        renderFlow();
    }

    void statusChanged(const Status &s) override
    {
        drawStatus(s);
        gBattPct = s.batteryPct;
        drawBattery();
        showScaling(s.scaling == Scaling::On ? SCALE_ON : s.scaling == Scaling::Done ? SCALE_DONE : SCALE_OFF);
        showReady(s.ready);
    }

    void service(uint32_t now) override
    {
        mirror::poll(now);
        lv_timer_handler();
        mirror::send(millis());
    }

    size_t stats(char *buf, size_t n) override
    {
        return snprintf(buf, n, "dma_free=%u dma_largest=%u spifails=%u at_fail_dma_largest=%u at_fail_dma_free=%u",
                        (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
                        (unsigned)gSpiFails, (unsigned)gSpiFailLargestDma, (unsigned)gSpiFailFreeDma);
    }
};

Display &prismDisplay()
{
    static PrismDisplay display;
    return display;
}
