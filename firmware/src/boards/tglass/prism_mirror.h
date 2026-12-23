// The prism mirror (optional, built in only when keys/mirror.txt exists): tools/mirror.py on a computer in
// the same Wi-Fi network asks for the prism's picture and shows it enlarged, for demos and recordings.
#pragma once
#include <lvgl.h>

namespace mirror {
#ifdef MIRROR_TOKEN
void begin(lv_obj_t *window);   // once, after the screen is set up: the part of the screen to mirror
void poll(uint32_t now);        // before the screen is refreshed
void send(uint32_t now);        // after the screen is refreshed
#else
inline void begin(lv_obj_t *) {}
inline void poll(uint32_t) {}
inline void send(uint32_t) {}
#endif
}
