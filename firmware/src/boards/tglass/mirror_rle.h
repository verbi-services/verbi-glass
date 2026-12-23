// Run-length coding for the prism mirror (tools/mirror.py shows the prism's picture on a computer).
// The picture is mostly black with a little text, so runs of one colour pack well.
//
// Pixels are 16-bit units. A token starts with a control byte c:
//   c < 128   c + 1 pixels follow as they are (2 bytes each, in memory order)
//   c >= 128  the one pixel that follows repeats c - 126 times (2 to 129)
// A token never straddles two packets, so every packet decodes on its own.
//
// Plain C++ with no board headers: tools/mirror_selftest.py compiles this file on a computer and checks
// that tools/mirror.py reads back exactly the pixels that went in.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Packs pixels from px[0..n) into out[0..cap). Returns the bytes written; *used is how many pixels they hold.
// Call again from px + *used for the next packet. *used is 0 only when cap is under 3 bytes.
static inline size_t vgmRleEncode(const uint16_t *px, size_t n, uint8_t *out, size_t cap, size_t *used)
{
    size_t i = 0, o = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && run < 129 && px[i + run] == px[i]) run++;
        if (run >= 2) {
            if (o + 3 > cap) break;
            out[o++] = (uint8_t)(126 + run);
            memcpy(out + o, &px[i], 2);
            o += 2;
            i += run;
            continue;
        }
        size_t len = 1;   // pixels up to where the next run starts
        while (i + len < n && len < 128 && !(i + len + 1 < n && px[i + len] == px[i + len + 1])) len++;
        const size_t fit = cap - o >= 3 ? (cap - o - 1) / 2 : 0;
        if (fit == 0) break;
        if (len > fit) len = fit;
        out[o++] = (uint8_t)(len - 1);
        memcpy(out + o, &px[i], len * 2);
        o += len * 2;
        i += len;
    }
    *used = i;
    return o;
}
