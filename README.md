# Verbi glasses

Firmware for the LILYGO T-Glass V2 (ESP32-S3) that streams the microphone to [Verbi](https://verbi.services)
and shows live captions and sound events on the prism.

<!-- Description, photos and the story of the build: to be written by the author. -->

## What you need

- A LILYGO T-Glass **V2** (the V3 is a different board and is not supported here).
- [PlatformIO](https://platformio.org/install/cli) (`pio` on your path).
- A Verbi API key. One command, no email:
  `curl -s -XPOST https://verbi.services/v1/signup`
- An [OpenRouter](https://openrouter.ai) key, for caption translation.
- A 2.4 GHz Wi-Fi network (the ESP32-S3 has no 5 GHz radio). On a Pixel hotspot turn on "Extend compatibility".

## Build and flash

```
git clone <this repository> verbi-glasses && cd verbi-glasses

# LilyGO's board support, at the commit the patch was made for, with our fix applied
git clone https://github.com/Xinyuan-LilyGO/T-GlassV2.git lilygo-t-glass-v2
git -C lilygo-t-glass-v2 checkout 35a3dca16b0908a7ae91c9ceaedc9a0200feea63
git -C lilygo-t-glass-v2 apply ../patches/lilygo-t-glass-v2.patch

# your keys (this folder is ignored by git)
mkdir keys
echo 'vb_sk_...'  > keys/glass.key        # Verbi API key
echo 'sk-or-...'  > keys/openrouter.key   # OpenRouter key
printf 'MyNetwork\nMyPassword\n' > keys/wifi.txt

cd firmware
pio run -t upload        # plug the glasses in over USB first
pio device monitor       # serial log, 115200 baud
```

The first build downloads the ESP32 toolchain into `.platformio/` inside this folder (about 2 GB).

## The keys folder

| File | Contents |
|---|---|
| `keys/glass.key` | Verbi API key (`vb_sk_…`) |
| `keys/openrouter.key` | OpenRouter key (`sk-or-…`), first non-empty line |
| `keys/wifi.txt` | Up to 3 networks, two lines each: name, then password. The first one in range wins. |
| `keys/relay.txt` | Optional. Line 1 the URL of your `relay/`, line 2 its token. See below. |
| `keys/mirror.txt` | Optional. A token of your own choosing, 8 to 40 letters and digits. With it the firmware includes the prism mirror (below). |

`firmware/inject_secrets.py` compiles them into the firmware at build time, so they never sit in a source file.
The key is readable by anyone who holds the device; that is fine for glasses you built for yourself.

## Using the glasses

- They stream whenever they are switched on. Captions appear as one flowing text, the way live-transcript
  pages show them: each new piece continues right after the one before it, with no line break between
  pieces, and the oldest words run off the top, fading out under the status line. The text is a little
  darker than white; each new piece appears white and settles to the text's brightness over three
  seconds, whatever comes after it, which shows where the new words begin (`kTextLevel`, `kNewFadeMs`
  and `kTopFadePx` in `firmware/src/main.cpp`). Lines for music, singing
  and sounds are switched off for now (`kShowEvents` in `firmware/src/main.cpp`); serial still logs the events.
- A tap on the touch pad (or the BOOT button) moves to the next caption language: English (the default), Russian, French,
  as heard. The choice is kept across restarts. With a language chosen, a caption appears once its
  translation has come, and only as the translation; one whose translation fails is not shown. Holding the
  pad shows the words as heard while it is held.
- The status line shows the caption language on the left (with a red "off" when the translation key is
  refused or out of credit) and the battery on the right. While Verbi is scaling up to meet load, the meter
  of Verbi's live demo page runs beside the battery: three amber bars filling one after another. Captions
  come late until the bars turn green for a moment and go (at most 30 s).
- Only captions go into the caption area. Connection, Wi-Fi, language and error messages are not shown on
  the prism; they are on serial.

## The prism mirror

What the prism shows is hard to film. With `keys/mirror.txt` in place when you build, a computer in the same
Wi-Fi network can show the prism's picture enlarged, pixel for pixel, for demos and screen recordings:

```
python3 tools/mirror.py          # then open http://localhost:8765
```

The page is black with the picture and nothing else. `--scale 6` enlarges it more (4 by default). Click the
picture to float it in a small window that stays above other windows (the browser's picture-in-picture), so
it can sit in a corner of a screen recording; click the page again to bring it back. In Chrome and Edge that
window has a title bar of its own, above the picture, and the browser writes the page's address in it. The
page answers to any name ending in `.localhost`, so opening `http://prism.localhost:8765` puts that name
there. If nothing
shows after ten seconds, your network may not pass broadcasts between its devices: run
`python3 tools/mirror.py --glasses 192.168.x.x` with the address the glasses print on serial (`WIFI ...`).

The glasses send a picture only while a viewer with the right token is asking, and only when the screen
changes. The pictures are not encrypted: they are as private as the Wi-Fi network they cross, so leave
`keys/mirror.txt` out of a build you wear outside. `python3 tools/mirror_selftest.py` checks the mirror's
coding and the viewer on a computer, without the glasses.

## Folders

| Folder | What |
|---|---|
| `firmware/` | The PlatformIO project. `src/main.cpp` is nearly all of it; `src/mirror_rle.h` packs the mirror's pictures. |
| `patches/` | Our fix to LilyGO's display driver (the header of the patch says what it does and why). |
| `relay/` | Optional small relay for translation requests, for a network that cannot reach OpenRouter directly. |
| `tools/` | `serial_log.py` (timestamped serial log), `tap.py` (record 8 s of exactly the audio the glasses stream), `ws_send.py` (send a WAV file to Verbi the way the glasses do), `mirror.py` and `mirror_selftest.py` (the prism mirror, above), `fontgen/` (regenerate the caption font). |

## Diagnostics on serial

`STATS` every 5 s (mic level, dropped audio, failed sends, screen memory, failed redraws, Wi-Fi signal, stalled
sends, frames received), `SLOWSEND` for any send over 0.3 s, `VGDIAG` on a failed redraw, `TR <lang> <ms>` per
translation, `TR warm-up` when the translation connection is opened ahead of the captions, `VERBI scaling up
began` / `over`, `MIRROR ...` when a mirror viewer comes or goes. Sending `s` runs the scaling-up meter
without Verbi scaling up (`S` ends it). Sending `r` returns 8 s of exactly the streamed audio (`tools/tap.py` saves it as a WAV file).

## Credits and licence

MIT, see `LICENSE`. Board support is [LilyGO's T-GlassV2](https://github.com/Xinyuan-LilyGO/T-GlassV2) (MIT).
The caption font is generated from DejaVu Sans, which ships with [LVGL](https://lvgl.io).
