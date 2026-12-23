#!/usr/bin/env bash
# Regenerates the prism's fonts into firmware/src/boards/tglass/fonts/ (needs `npm install` here once).
# LVGL's built-in Montserrat is English-only and starts at 8 px; these are DejaVu Sans (shipped with LVGL).
#   caption_font_10  everything on the prism: accented Latin, Romanian, Greek, Cyrillic, typographic
#                    punctuation, euro, music notes (the music line, as in Verbi's live demo)
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
FW="$HERE/../../firmware"
TTF="$FW/.pio/libdeps/glass/lvgl/scripts/built_in_font/DejaVuSans.ttf"
OUT="$FW/src/boards/tglass/fonts"
CONV="$HERE/node_modules/.bin/lv_font_conv"
mkdir -p "$OUT"
"$CONV" --bpp 4 --size 10 --font "$TTF" \
  -r 0x20-0x7E,0xA0-0x17F,0x218-0x21B,0x370-0x3FF,0x400-0x45F,0x2010-0x2026,0x20AC,0x2669-0x266F \
  --format lvgl --no-compress --lv-include lvgl.h -o "$OUT/caption_font_10.c"
echo "fonts written to $OUT"
