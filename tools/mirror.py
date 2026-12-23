#!/usr/bin/env python3
"""Show the glasses' prism on this computer, enlarged: the same pixels, as the glasses draw them.

  mirror.py [--glasses IP] [--scale 4] [--http 8765] [--token-file ../keys/mirror.txt]

The glasses and this computer must be in the same Wi-Fi network, and the firmware must have been built
with keys/mirror.txt (the token in it is what lets a viewer in). Then open http://localhost:8765 :
a black page with the prism's picture and nothing else, ready for a screen recording.

Without --glasses the viewer calls out to the whole network (a broadcast). Some networks do not pass
broadcasts between their devices; then give the glasses' address, which the firmware prints on serial
("WIFI 192.168.x.x ...").

Python's standard library only.
"""
import argparse
import os
import socket
import struct
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = 4210            # the glasses listen here (kMirrorPort in the firmware)
HELLO_EVERY = 0.25     # seconds; each hello also tells the glasses which picture we have
QUIET_AFTER = 5.0      # nothing from the glasses for this long: call out to the whole network again


def rgba_of(pixel_bytes, swapped):
    """RGB565 pixels (2 bytes each, as the glasses hold them in memory) -> RGBA bytes."""
    out = bytearray(len(pixel_bytes) * 2)
    o = 0
    for i in range(0, len(pixel_bytes), 2):
        a, b = pixel_bytes[i], pixel_bytes[i + 1]
        v = (a << 8 | b) if swapped else (b << 8 | a)
        r, g, bl = v >> 11, (v >> 5) & 63, v & 31
        out[o] = r << 3 | r >> 2
        out[o + 1] = g << 2 | g >> 4
        out[o + 2] = bl << 3 | bl >> 2
        out[o + 3] = 255
        o += 4
    return bytes(out)


def unpack(payload):
    """One packet's run-length coded payload -> its pixels (2 bytes each). See firmware/src/boards/tglass/mirror_rle.h."""
    out = bytearray()
    i, n = 0, len(payload)
    while i < n:
        c = payload[i]
        i += 1
        if c < 128:
            size = (c + 1) * 2
            if i + size > n:
                raise ValueError("a packet ends inside its pixels")
            out += payload[i:i + size]
            i += size
        else:
            if i + 2 > n:
                raise ValueError("a packet ends inside a repeated pixel")
            out += payload[i:i + 2] * (c - 126)
            i += 2
    return out


class Assembler:
    """Collects a picture's packets (in any order) and returns the picture once all of them are in."""

    def __init__(self):
        self.seq = None
        self.parts = {}
        self.last = None

    def add(self, packet):
        """-> (seq, width, height, rgba) when this packet completes a picture, else None."""
        if len(packet) < 12 or packet[:4] != b"VGF1":
            return None
        seq, idx, flags, w, h = struct.unpack_from("<HBBBB", packet, 4)
        if seq != self.seq:   # a newer picture replaces whatever was still incomplete
            self.seq, self.parts, self.last = seq, {}, None
        self.parts[idx] = packet[12:]
        if flags & 1:
            self.last = idx
        if self.last is None or any(i not in self.parts for i in range(self.last + 1)):
            return None
        try:
            pixels = b"".join(unpack(self.parts[i]) for i in range(self.last + 1))
        except ValueError:
            pixels = b""
        self.parts, self.last = {}, None
        if len(pixels) != w * h * 2:
            return None
        return seq, w, h, rgba_of(pixels, bool(flags & 2))


class Viewer:
    """Says hello to the glasses and keeps the latest picture."""

    def __init__(self, token, glasses=None, port=PORT, log=print):
        self.token, self.glasses, self.port, self.log = token, glasses, port, log
        self.cond = threading.Condition()
        self.count = 0        # pictures received
        self.picture = None   # (width, height, rgba)
        self.have = 0         # the glasses' number of the picture we hold (0: none)
        self.alive = False    # the glasses answered within the last QUIET_AFTER seconds
        self.stop = False
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.sock.bind(("", 0))
        self.sock.settimeout(0.05)

    def run(self):
        asm = Assembler()
        source, last_heard, last_hello, warned = None, 0.0, 0.0, False
        started = time.monotonic()
        while not self.stop:
            now = time.monotonic()
            if source and now - last_heard > QUIET_AFTER:
                self.log(f"the glasses at {source[0]} stopped answering; calling out again")
                source, self.alive = None, False
            if now - last_hello >= HELLO_EVERY:
                last_hello = now
                hello = f"VGM1 {self.token} {self.have}".encode()
                to = source or ((self.glasses, self.port) if self.glasses else ("255.255.255.255", self.port))
                try:
                    self.sock.sendto(hello, to)
                except OSError as e:
                    if not warned:
                        self.log(f"cannot send to {to[0]}: {e}" + (
                            " (on a Mac: allow the program you started this from under System Settings > "
                            "Privacy & Security > Local Network)" if e.errno == 65 else ""))
                        warned = True
            if not source and not warned and now - started > 10:
                self.log("no answer yet. Are the glasses on, in this network, and built with keys/mirror.txt? "
                         "If so, try --glasses with their address.")
                warned = True
            try:
                packet, addr = self.sock.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                continue
            if packet[:4] == b"VGK1" and len(packet) == 6:   # "still here": the screen has not changed
                source, last_heard, self.alive = addr, time.monotonic(), True
                continue
            got = asm.add(packet)
            if not got:
                continue
            seq, w, h, rgba = got
            if source != addr or not self.count:
                self.log(f"picture from the glasses at {addr[0]}: {w} x {h} pixels")
            source, last_heard, self.alive = addr, time.monotonic(), True
            with self.cond:
                self.have = seq
                self.picture = (w, h, rgba)
                self.count += 1
                self.cond.notify_all()

    def wait(self, after, timeout):
        """The first picture numbered above `after`: (count, width, height, rgba), or None on timeout."""
        with self.cond:
            self.cond.wait_for(lambda: self.count > after, timeout)
            if self.count <= after:
                return None
            return (self.count,) + self.picture


PAGE = """<!doctype html>
<meta charset="utf-8">
<title>prism (waiting for the glasses)</title>
<style>
  html, body { margin: 0; height: 100%; background: #000; }
  body { display: flex; align-items: center; justify-content: center; }
  canvas { image-rendering: pixelated; cursor: pointer; }
  video { position: fixed; width: 1px; height: 1px; opacity: 0; pointer-events: none; }
</style>
<canvas id="c" width="1" height="1" title="Click to float the prism above other windows; click again to bring it back"></canvas>
<video id="v" muted playsinline></video>
<script>
const scale = __SCALE__, c = document.getElementById('c'), ctx = c.getContext('2d');
let after = 0;

// The floating window. A click puts the picture into a small window that stays above other windows, so it
// can sit in a corner of a screen recording whatever is clicked meanwhile. Two kinds, the first where the
// browser has it (Chrome, Edge):
//  - a picture-in-picture window with a page of its own: the picture sits whole under the window's title bar;
//  - the picture-in-picture window for videos, on which the browser lays its controls over the picture's top.
//    It shows a video, so the picture goes, enlarged without smoothing, into a second canvas whose frames
//    are that video.
// Either is fed by hand after every picture: the page may be hidden behind other windows, where a browser
// stops painting it but still runs this code.
const docPip = window.documentPictureInPicture;
let fl = null, fctx = null;     // the floating window's own canvas, while that window is open
async function floatOwnWindow() {
  const w = await docPip.requestWindow({width: c.width * 3, height: c.height * 3});
  w.document.title = 'prism';
  w.document.documentElement.style.cssText = 'height: 100%; background: #000';
  w.document.body.style.cssText = 'margin: 0; height: 100%; background: #000; overflow: hidden';
  fl = w.document.createElement('canvas');
  fl.style.cssText = 'display: block; width: 100%; height: 100%; object-fit: contain; image-rendering: pixelated';
  w.document.body.append(fl);
  fctx = fl.getContext('2d');
  w.addEventListener('pagehide', () => { fl = fctx = null; });
  feed();
}
const FLOAT = 6, big = document.createElement('canvas'), bctx = big.getContext('2d'), v = document.getElementById('v');
let track = null, trouble = '';
function feed() {
  if (fl) {
    if (fl.width !== c.width || fl.height !== c.height) { fl.width = c.width; fl.height = c.height; }
    fctx.drawImage(c, 0, 0);
  }
  if (docPip) return;
  if (big.width !== c.width * FLOAT || big.height !== c.height * FLOAT) {
    big.width = c.width * FLOAT; big.height = c.height * FLOAT;
  }
  bctx.imageSmoothingEnabled = false;
  bctx.drawImage(c, 0, 0, big.width, big.height);
  if (!track) {
    const stream = big.captureStream(0);
    track = stream.getVideoTracks()[0];
    v.srcObject = stream;
    v.play().catch(() => {});
  }
  track.requestFrame();
}
document.addEventListener('click', async () => {
  try {
    trouble = '';
    if (docPip) {
      if (docPip.window) docPip.window.close();
      else if (after) await floatOwnWindow();
    } else if (document.pictureInPictureElement) await document.exitPictureInPicture();
    else if (after) {
      feed();
      if (v.readyState < 1)   // a click in the first moments: the video is not ready until its first frame lands
        await Promise.race([new Promise(r => v.addEventListener('loadedmetadata', r, {once: true})),
                            new Promise(r => setTimeout(r, 3000))]);
      await v.requestPictureInPicture();
    }
  } catch (e) {
    trouble = ' (cannot float: ' + e.message + ')';
    document.title = 'prism' + trouble;
  }
});
async function loop() {
  for (;;) {
    try {
      const r = await fetch('/frame?after=' + after);
      const there = r.headers.get('X-Glasses') === 'there';
      if (r.status === 200) {
        const buf = await r.arrayBuffer(), d = new DataView(buf);
        after = d.getUint32(0, true);
        const w = d.getUint16(4, true), h = d.getUint16(6, true);
        if (c.width !== w || c.height !== h) {
          c.width = w; c.height = h;
          c.style.width = w * scale + 'px'; c.style.height = h * scale + 'px';
        }
        ctx.putImageData(new ImageData(new Uint8ClampedArray(buf, 8), w, h), 0, 0);
        feed();
      }
      if (after) document.title = (there ? 'prism' : 'prism (the glasses stopped answering)') + trouble;
    } catch (e) {
      document.title = 'prism (mirror.py is not running)';
      await new Promise(r => setTimeout(r, 1000));
    }
  }
}
loop();
</script>
"""


def serve(viewer, http_port, scale):
    page = PAGE.replace("__SCALE__", str(scale)).encode()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/" or self.path.startswith("/?"):
                self.reply(200, "text/html; charset=utf-8", page)
            elif self.path.startswith("/frame"):
                try:
                    after = int(self.path.split("after=")[1].split("&")[0])
                except (IndexError, ValueError):
                    after = 0
                got = viewer.wait(after, 2)
                if not got:
                    self.reply(204, "application/octet-stream", b"")
                else:
                    count, w, h, rgba = got
                    self.reply(200, "application/octet-stream", struct.pack("<IHH", count, w, h) + rgba)
            else:
                self.reply(404, "text/plain", b"not found")

        def reply(self, code, kind, body):
            try:
                self.send_response(code)
                self.send_header("Content-Type", kind)
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.send_header("X-Glasses", "there" if viewer.alive else "gone")
                self.end_headers()
                self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError):
                pass   # the page was closed

        def log_message(self, *args):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", http_port), Handler)
    server.daemon_threads = True
    return server


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="Show the glasses' prism on this computer.")
    ap.add_argument("--glasses", help="the glasses' address, if calling out to the whole network finds nothing")
    ap.add_argument("--scale", type=int, default=4, help="how many screen pixels per prism pixel (default 4)")
    ap.add_argument("--http", type=int, default=8765, help="port of the page on this computer (default 8765)")
    ap.add_argument("--token-file", default=os.path.join(here, "..", "keys", "mirror.txt"))
    args = ap.parse_args()
    try:
        token = next(l.strip() for l in open(args.token_file) if l.strip())
    except (OSError, StopIteration):
        raise SystemExit(f"no token in {args.token_file}: put the same token there that the firmware was built with")
    viewer = Viewer(token, args.glasses)
    threading.Thread(target=viewer.run, daemon=True).start()
    server = serve(viewer, args.http, max(1, args.scale))
    print(f"open http://localhost:{args.http}  (Ctrl-C to stop)")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
