# Verbi glasses

A prototype of glasses that translate what the wearer hears, in real time. Built on the LILYGO T-Glass V2
(ESP32-S3), using the [Verbi](https://verbi.services) speech recognition service.

The glasses stream their microphone to Verbi over Wi-Fi and show the words on the prism a moment later:
translated into English, Russian or French, or just as they were spoken.

A video of the glasses at work is in
[this post on r/esp32](https://www.reddit.com/r/esp32/comments/1ys18bq/livetranslation_with_an_esp32_powered_prism/).

The same firmware has a second build for a bare ESP32-S3 board with a microphone wired to it: no glasses, no
screen, the captions on the serial port. See [A bare ESP32-S3 board](#a-bare-esp32-s3-board-with-a-microphone).

## What you need

- A LILYGO T-Glass **V2** (the V3 is a different board and is not supported here), or any ESP32-S3 board
  and a microphone (below).
- [PlatformIO](https://platformio.org/install/cli) (`pio` on your path).
- A Verbi API key. One command, no email, no card:
  `curl -s -XPOST "https://verbi.services/v1/signup?s=glass-repo"`
  (`s=glass-repo` only tells Verbi that the key was made from this page.) The answer is JSON; the key is
  its `api_key` (`vb_sk_…`). It is shown this once and cannot be recovered, so save it. See [The Verbi key](#the-verbi-key) for what it allows.
- Optional, for caption translation: an [OpenRouter](https://openrouter.ai) key with some credit on it
  (the model, `deepseek/deepseek-v4.1-flash`, is a paid one). Without the key the build still works and
  shows the captions as heard.
- A 2.4 GHz Wi-Fi network (the ESP32-S3 has no 5 GHz radio). On a Pixel hotspot turn on "Extend compatibility".

## Build and flash

```
git clone https://github.com/verbi-services/verbi-glass.git && cd verbi-glass

# LilyGO's board support, at the commit the patch was made for, with our fix applied
git clone https://github.com/Xinyuan-LilyGO/T-GlassV2.git lilygo-t-glass-v2
git -C lilygo-t-glass-v2 checkout 35a3dca16b0908a7ae91c9ceaedc9a0200feea63
git -C lilygo-t-glass-v2 apply ../patches/lilygo-t-glass-v2.patch

# your keys (this folder is ignored by git)
mkdir keys
echo 'vb_sk_...'  > keys/glass.key        # Verbi API key
echo 'sk-or-...'  > keys/openrouter.key   # OpenRouter key (optional: leave it out for captions as heard)
printf 'MyNetwork\nMyPassword\n' > keys/wifi.txt

cd firmware
pio run -t upload        # plug the glasses in over USB first
pio device monitor       # serial log, 115200 baud
```

The first build downloads the ESP32 toolchain into `.platformio/` inside this folder (about 2 GB).

## A bare ESP32-S3 board with a microphone

No glasses needed: the `bare` build runs on any ESP32-S3 board with 4 MB of flash or more and prints the
captions on serial. It needs nothing of LilyGO's, so skip the three `lilygo-t-glass-v2` lines above.

1. Wire a microphone to three free pins (two for a PDM microphone) and to 3.3 V and ground. The build's
   defaults, for a standard I2S microphone such as the INMP441:

   | Microphone pin | ESP32-S3 | Setting |
   |---|---|---|
   | VDD | 3V3 | |
   | GND | GND | |
   | SCK (BCLK) | GPIO 4 | `MIC_PIN_CLK` |
   | WS (LRCL) | GPIO 5 | `MIC_PIN_WS` |
   | SD (DOUT) | GPIO 6 | `MIC_PIN_DATA` |
   | L/R (SELECT) | GND | `MIC_RIGHT=0`; tied to 3V3 instead, set `MIC_RIGHT=1` |

   A PDM microphone has two signal pins: CLK to `MIC_PIN_CLK`, DATA to `MIC_PIN_DATA`, and `MIC_PDM=1`.
   Any free GPIOs will do; avoid the ones your board uses for its flash, PSRAM, USB and boot straps.
2. In `firmware/platformio.ini`, under `[env:bare]`, set the kind of microphone and the pins:
   `MIC_PDM` (0 for a standard I2S microphone such as the INMP441, 1 for a PDM one), `MIC_PIN_CLK`,
   `MIC_PIN_WS`, `MIC_PIN_DATA`, `MIC_RIGHT`, `MIC_GAIN`. The comments there also say what to add for a
   board whose only USB port is the chip's own, and for a module with PSRAM.
3. In `firmware/`: `pio run -e bare -t upload`, then `pio device monitor`.

On serial, among the diagnostics:

```
== EN                                  the status: caption language, "translation off", "Verbi is scaling up"
>> Hello everyone                      a new piece of the text
>>+ .                                  what was added to the piece before (its end mark)
```

The BOOT button does what the glasses' touch pad does: a tap moves to the next caption language, holding it
prints the text as heard.

**PSRAM.** With PSRAM the chip holds the newest 30 s of audio through a stalled send. Without it
the buffer comes out of the ordinary memory, where Wi-Fi and the two TLS connections need about 120 KB of the
219 KB there is, so it holds 2 s: the build works, but a send that stalls for longer than that loses audio
(`dropped` in the `STATS` line), and sends do stall for seconds now and then. A module with PSRAM is the better choice.

**What was tested.** The bare build was run on the T-Glass V2's own chip and PDM microphone with the prism
left dark (`pio run -e bare_tglass -t upload`), with its 2 MB of PSRAM and without. The standard I2S path
(INMP441 and the like) and 8 MB octal PSRAM compile but have not been run on hardware.

## The keys folder

| File | Contents |
|---|---|
| `keys/glass.key` | Verbi API key (`vb_sk_…`) |
| `keys/openrouter.key` | Optional. OpenRouter key (`sk-or-…`), first non-empty line. Without it the captions are shown as heard and the button does not change the language. |
| `keys/wifi.txt` | Up to 3 networks, two lines each: name, then password. They are tried in this order; the first one in range wins. |
| `keys/relay.txt` | Optional. Line 1 the URL of your `relay/`, line 2 its token. See below. |
| `keys/mirror.txt` | Optional. A token of your own choosing, 8 to 40 letters and digits. With it the firmware includes the prism mirror (below). |

`firmware/inject_secrets.py` compiles them into the firmware at build time, so they never sit in a source file.
The key is readable by anyone who holds the device; that is fine for glasses you built for yourself.

## The Verbi key

- A key made without an email has a free allowance of 2 hours of speech a month, and silence is not
  counted. Verifying an email on the account raises it. The current figures and prices are in
  [llms.txt](https://verbi.services/llms.txt).
- When the allowance is used up Verbi refuses the stream. The firmware prints `VERBI ERROR` with the reason
  on serial and tries again every 3 s; nothing is shown on the prism.
- Verbi allows 3 new accounts per 30 days from one network, and trying the live demo on verbi.services
  makes one of them.

## Using the glasses

- They stream whenever they are switched on. Captions appear as one flowing text, the way live-transcript
  pages show them: each new piece continues right after the one before it, with no line break between
  pieces, and the oldest words run off the top, fading out under the status line. The text is a little
  darker than white; each new piece appears white and settles to the text's brightness over three
  seconds, whatever comes after it, which shows where the new words begin (`kTextLevel`, `kNewFadeMs`
  and `kTopFadePx` in `firmware/src/boards/tglass/display_prism.cpp`). Lines for music, singing
  and sounds are switched off for now (`kShowEvents` in `firmware/src/config.h`); serial still logs the events.
- A tap on the touch pad (or the BOOT button) moves to the next caption language: English (the default), Russian, French,
  as heard. The choice is kept across restarts. With a language chosen, a caption appears once its
  translation has come, and only as the translation; one whose translation fails is not shown. Holding the
  pad shows the words as heard while it is held. Speech that Verbi detects as already being in the chosen
  language is not translated: it is shown at once, exactly as Verbi sent it.
- The status line shows the caption language on the left (with a red "off" when the translation key is
  refused or out of credit) and the battery on the right. While Verbi is scaling up to meet load, the meter
  of Verbi's live demo page runs beside the battery: three amber bars filling one after another. Captions
  come late until the bars turn green for a moment and go (at most 30 s). From switch-on, and again after a
  lost connection, a small amber dot blinks left of the battery until the glasses are connected; it turns
  green for a moment and goes, and from then on words are captioned on time. What the microphone heard
  before the connection opened is not sent: it would only put every caption that far behind. On serial the status line says "getting ready" for the same stretch.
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

## How the firmware is put together

Everything is in `firmware/src/`. Three parts are swappable, each behind a small header:

| Header | What it stands for | What implements it |
|---|---|---|
| `mic.h` | The microphone: 16 kHz, mono, 16-bit samples | `mic_i2s.cpp`: a PDM or a standard I2S microphone, by its pins |
| `display.h` | Where the captions and the status go | `boards/tglass/display_prism.cpp` (the prism, LVGL), `display_serial.cpp` (the serial port) |
| `board.h` | Which microphone and display a board has, its button and battery | `boards/tglass/`, `boards/bare/` |

The rest does not know which board it runs on:

| File | What |
|---|---|
| `main.cpp` | Starts the parts, carries what the tasks report over to the loop, runs the loop (button, status, serial commands, `STATS`) |
| `config.h` | Every number and name worth changing |
| `capture.cpp` | Mic task: 20 ms blocks, DC offset removed, gain added, into the audio ring (`audio_ring.h`) |
| `verbi.cpp`, `wifi_nets.cpp` | Net task: Wi-Fi, the live socket to Verbi, audio out, Verbi's replies in |
| `translate.cpp` | Translation task: one request per caption over one kept-alive TLS connection |
| `captions.cpp` | The text on show: pieces, their translations and end marks |

To show the captions on another screen, write a class with the four calls of `display.h`
(`display_serial.cpp` is the smallest example) and return it from your board's `display()`. To use another
microphone, do the same with `mic.h`. To add a board, copy `boards/bare/`, change what its functions
return, and add an environment to `platformio.ini` whose `build_src_filter` picks your folder.

## Folders

| Folder | What |
|---|---|
| `firmware/` | The PlatformIO project (above). `platformio.ini` holds the builds: `glass`, `bare`, `bare_tglass`. |
| `patches/` | Our fix to LilyGO's display driver (the header of the patch says what it does and why). |
| `relay/` | Optional small relay for translation requests, for a network that cannot reach OpenRouter directly. |
| `tools/` | `serial_log.py` (timestamped serial log), `tap.py` (record 8 s of exactly the audio the glasses stream), `ws_send.py` (send a WAV file to Verbi the way the glasses do), `mirror.py` and `mirror_selftest.py` (the prism mirror, above), `fontgen/` (regenerate the caption font). |

## Diagnostics on serial

`STATS` every 5 s (mic level, dropped audio, failed sends, free memory and its largest block, Wi-Fi signal, stalled
sends, frames received; on the glasses also screen memory and failed redraws), `SLOWSEND` for any send over 0.3 s, `VGDIAG` on a failed redraw, `TR <lang> <ms>` per
translation, `TR warm-up` when the translation connection is opened ahead of the captions, `VERBI scaling up
began` / `over`, `MIRROR ...` when a mirror viewer comes or goes. Sending `s` runs the scaling-up meter
without Verbi scaling up (`S` ends it). Sending `r` returns 8 s of exactly the streamed audio (`tools/tap.py` saves it as a WAV file).

## Credits and licence

MIT, see `LICENSE`. Board support is [LilyGO's T-GlassV2](https://github.com/Xinyuan-LilyGO/T-GlassV2) (MIT).
The caption font is generated from DejaVu Sans, which ships with [LVGL](https://lvgl.io).
