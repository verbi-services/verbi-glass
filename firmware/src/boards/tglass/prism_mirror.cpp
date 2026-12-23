#include "prism_mirror.h"
#ifdef MIRROR_TOKEN
#include <Arduino.h>
#include <WiFi.h>
#include <lwip/sockets.h>
#include "mirror_rle.h"

// ---- Prism mirror (loop side). A viewer (tools/mirror.py) says hello over UDP several times a second, with
// the token of keys/mirror.txt and the number of the last picture it has. While a viewer is there, every
// screen refresh is also copied into a shadow of the window, and the shadow goes out run-length coded in
// packets of at most 1400 bytes. A picture goes out only when the screen changed or the viewer lacks the
// latest one; in between, a 6-byte answer once a second tells the viewer the glasses are still there.
// With nobody watching this costs one socket poll every 100 ms and no traffic.
// The pictures are not encrypted: they are as private as the Wi-Fi network they cross.
static const uint16_t kMirrorPort = 4210;
static const uint32_t kMirrorViewerMs = 5000;   // a viewer not heard from for this long is gone
static const uint32_t kMirrorMinGapMs = 120;    // at most ~8 pictures a second
static const uint32_t kMirrorResendMs = 400;    // the viewer still lacks the latest picture: send it again
static int gMirSock = -1;
static struct sockaddr_in gMirTo;
static bool gMirOn = false, gMirDirty = false;
static uint32_t gMirSeenAt = 0, gMirSentAt = 0, gMirFrames = 0, gMirFails = 0;
static uint16_t gMirSeq = 0, gMirViewerHas = 0;
static uint16_t *gMirShadow = nullptr;          // the window's pixels as last drawn (PSRAM)
static lv_area_t gMirArea;                      // the window on the panel
static lv_obj_t *gWin;
static void (*gMirOrigFlush)(lv_disp_drv_t *, const lv_area_t *, lv_color_t *) = nullptr;

static_assert(sizeof(lv_color_t) == sizeof(uint16_t), "the mirror expects 16-bit colour");

// Wraps the display's flush: what goes to the panel also goes into the shadow while a viewer is there.
static void mirrorFlush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    if (gMirOn && gMirShadow) {
        const int aw = area->x2 - area->x1 + 1, mw = gMirArea.x2 - gMirArea.x1 + 1;
        const int x1 = max((int)area->x1, (int)gMirArea.x1), x2 = min((int)area->x2, (int)gMirArea.x2);
        const int y1 = max((int)area->y1, (int)gMirArea.y1), y2 = min((int)area->y2, (int)gMirArea.y2);
        if (x1 <= x2 && y1 <= y2) {
            for (int y = y1; y <= y2; y++) {
                memcpy(gMirShadow + (y - gMirArea.y1) * mw + (x1 - gMirArea.x1),
                       color_p + (y - area->y1) * aw + (x1 - area->x1), (x2 - x1 + 1) * sizeof(uint16_t));
            }
            gMirDirty = true;
        }
    }
    gMirOrigFlush(drv, area, color_p);
}

static void mirrorViewerCame()
{
    if (!gMirShadow) {
        lv_obj_update_layout(lv_scr_act());
        lv_obj_get_coords(gWin, &gMirArea);
        const int w = gMirArea.x2 - gMirArea.x1 + 1, h = gMirArea.y2 - gMirArea.y1 + 1;
        if (w < 1 || h < 1 || w > 255 || h > 255) return;
        gMirShadow = (uint16_t *)ps_calloc((size_t)w * h, sizeof(uint16_t));
        if (!gMirShadow) return;
    }
    gMirOn = true;
    gMirFrames = gMirFails = 0;
    lv_obj_invalidate(lv_scr_act());   // the next refresh fills the shadow
    Serial.printf("MIRROR viewer %s:%u window %dx%d at %d,%d\n", inet_ntoa(gMirTo.sin_addr), (unsigned)ntohs(gMirTo.sin_port),
                  (int)(gMirArea.x2 - gMirArea.x1 + 1), (int)(gMirArea.y2 - gMirArea.y1 + 1), (int)gMirArea.x1, (int)gMirArea.y1);
}

namespace mirror {

void begin(lv_obj_t *window)
{
    gWin = window;
    lv_disp_drv_t *drv = lv_disp_get_default()->driver;
    gMirOrigFlush = drv->flush_cb;
    drv->flush_cb = mirrorFlush;
}

void poll(uint32_t now)
{
    static uint32_t lastPoll = 0;
    if (WiFi.status() != WL_CONNECTED) return;
    if (gMirSock < 0) {
        int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s < 0) return;
        struct sockaddr_in me = {};
        me.sin_family = AF_INET;
        me.sin_port = htons(kMirrorPort);
        me.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(s, (struct sockaddr *)&me, sizeof(me)) < 0 || fcntl(s, F_SETFL, O_NONBLOCK) < 0) {
            close(s);
            return;
        }
        gMirSock = s;
        Serial.printf("MIRROR listening on udp %u\n", (unsigned)kMirrorPort);
    }
    if (now - lastPoll >= 100) {
        lastPoll = now;
        static const char hello[] = "VGM1 " MIRROR_TOKEN " ";   // then the number of the picture the viewer has
        char buf[96];
        for (int k = 0; k < 4; k++) {
            struct sockaddr_in from;
            socklen_t fl = sizeof(from);
            int n = recvfrom(gMirSock, buf, sizeof(buf) - 1, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
            if (n <= 0) break;
            if (n < (int)sizeof(hello) - 1 || memcmp(buf, hello, sizeof(hello) - 1)) continue;   // not ours
            buf[n] = 0;
            gMirViewerHas = (uint16_t)atoi(buf + sizeof(hello) - 1);
            bool fresh = !gMirOn || from.sin_addr.s_addr != gMirTo.sin_addr.s_addr || from.sin_port != gMirTo.sin_port;
            gMirTo = from;
            gMirSeenAt = now;
            if (fresh) mirrorViewerCame();
            static uint32_t lastAnswer = 0;
            if (now - lastAnswer >= 1000) {   // "still here, and my latest picture is number ..."
                lastAnswer = now;
                const uint8_t answer[6] = {'V', 'G', 'K', '1', (uint8_t)(gMirSeq & 0xff), (uint8_t)(gMirSeq >> 8)};
                sendto(gMirSock, answer, sizeof(answer), 0, (struct sockaddr *)&gMirTo, sizeof(gMirTo));
            }
        }
    }
    if (gMirOn && now - gMirSeenAt > kMirrorViewerMs) {
        gMirOn = false;
        Serial.printf("MIRROR viewer gone pictures=%u failed=%u\n", (unsigned)gMirFrames, (unsigned)gMirFails);
    }
}

void send(uint32_t now)
{
    if (!gMirOn || !gMirShadow) return;
    const bool changed = gMirDirty && now - gMirSentAt >= kMirrorMinGapMs;
    const bool missed = gMirViewerHas != gMirSeq && now - gMirSentAt >= kMirrorResendMs;
    if (!changed && !missed) return;
    gMirDirty = false;
    gMirSentAt = now;
    if (++gMirSeq == 0) gMirSeq = 1;   // 0 is the viewer's "nothing yet"

    static uint8_t pkt[1400];
    const int w = gMirArea.x2 - gMirArea.x1 + 1, h = gMirArea.y2 - gMirArea.y1 + 1;
    const size_t n = (size_t)w * h;
    uint8_t idx = 0;
    for (size_t i = 0; i < n; idx++) {
        size_t used = 0;
        const size_t len = vgmRleEncode(gMirShadow + i, n - i, pkt + 12, sizeof(pkt) - 12, &used);
        if (!used) return;
        i += used;
        memcpy(pkt, "VGF1", 4);
        pkt[4] = gMirSeq & 0xff;
        pkt[5] = gMirSeq >> 8;
        pkt[6] = idx;
        pkt[7] = (i >= n ? 1 : 0) | (LV_COLOR_16_SWAP ? 2 : 0);   // last packet of the picture; bytes swapped
        pkt[8] = (uint8_t)w;
        pkt[9] = (uint8_t)h;
        pkt[10] = pkt[11] = 0;
        int sent = -1;
        for (int tries = 0; tries < 5 && sent < 0; tries++) {
            sent = sendto(gMirSock, pkt, 12 + len, 0, (struct sockaddr *)&gMirTo, sizeof(gMirTo));
            if (sent < 0) {
                if (errno != ENOMEM && errno != EAGAIN) break;
                delay(2);   // the Wi-Fi send queue is full: let it drain
            }
        }
        if (sent < 0) {
            gMirFails++;
            return;   // the viewer will not have this picture, so it goes out again in kMirrorResendMs
        }
    }
    gMirFrames++;
}

}   // namespace mirror
#endif
