#!/usr/bin/env python3
"""Check the prism mirror without the glasses: mirror_selftest.py

Compiles the firmware's own run-length coder (firmware/src/boards/tglass/mirror_rle.h) for this computer, packs test
pictures with it into packets laid out as the firmware lays them out, and checks that tools/mirror.py
reads back exactly the pixels that went in: packets in order, out of order, and with one missing. Then
it plays the glasses over real UDP on this computer, including a lost picture that must be asked for again.
Needs a C++ compiler (c++). Exits 0 when everything holds.
"""
import os
import random
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mirror  # noqa: E402

HARNESS = r"""
#include <cstdio>
#include <vector>
#include "mirror_rle.h"
// stdin: width, height (one byte each), bytes-swapped flag (one byte), 16-bit sequence number, then the
// pixels. stdout: packets, each preceded by its length (16-bit). The packet layout is mirrorSend()'s.
int main() {
    unsigned char head[5];
    if (fread(head, 1, 5, stdin) != 5) return 2;
    const int w = head[0], h = head[1];
    const unsigned seq = head[3] | head[4] << 8;
    std::vector<uint16_t> px((size_t)w * h);
    if (fread(px.data(), 2, px.size(), stdin) != px.size()) return 2;
    static uint8_t pkt[1400];
    const size_t n = px.size();
    uint8_t idx = 0;
    for (size_t i = 0; i < n; idx++) {
        size_t used = 0;
        const size_t len = vgmRleEncode(px.data() + i, n - i, pkt + 12, sizeof(pkt) - 12, &used);
        if (!used) return 3;
        i += used;
        memcpy(pkt, "VGF1", 4);
        pkt[4] = seq & 0xff; pkt[5] = seq >> 8; pkt[6] = idx;
        pkt[7] = (i >= n ? 1 : 0) | (head[2] ? 2 : 0);
        pkt[8] = (uint8_t)w; pkt[9] = (uint8_t)h; pkt[10] = pkt[11] = 0;
        const uint16_t total = (uint16_t)(12 + len);
        fwrite(&total, 2, 1, stdout);
        fwrite(pkt, 1, total, stdout);
    }
    return 0;
}
"""


def build(tmp):
    src, exe = os.path.join(tmp, "harness.cpp"), os.path.join(tmp, "harness")
    open(src, "w").write(HARNESS)
    subprocess.run(["c++", "-std=c++11", "-O1", "-Wall", "-Werror", "-I", os.path.join(HERE, "..", "firmware", "src", "boards", "tglass"),
                    src, "-o", exe], check=True)
    return exe


def packets_of(exe, w, h, swapped, seq, pixels):
    data = bytes([w, h, 1 if swapped else 0, seq & 0xff, seq >> 8]) + struct.pack(f"<{len(pixels)}H", *pixels)
    out = subprocess.run([exe], input=data, stdout=subprocess.PIPE, check=True).stdout
    packets, i = [], 0
    while i < len(out):
        (n,) = struct.unpack_from("<H", out, i)
        packets.append(out[i + 2:i + 2 + n])
        i += 2 + n
    return packets


def expected_rgba(pixels, swapped):
    """Worked out here on its own, not with mirror.py's code. 5 and 6 bits widen to 8 by repeating their top
    bits, as displays do (31 -> 255, 0 -> 0); rounding r * 255 / 31 instead differs by one level in places."""
    out = bytearray()
    for stored in pixels:
        v = ((stored & 0xff) << 8 | stored >> 8) if swapped else stored
        r, g, b = v >> 11, (v >> 5) & 63, v & 31
        out += bytes([(r << 3) + (r >> 2), (g << 2) + (g >> 4), (b << 3) + (b >> 2), 255])
    return bytes(out)


def pictures(rng):
    def caption_like(w, h):   # black, with rows of "text": short runs of a few shades
        px = [0] * (w * h)
        for row in range(4, h - 10, 14):
            for y in range(row, row + 9):
                x = 3
                while x < w - 3:
                    run = rng.randint(1, 4)
                    shade = rng.choice([0, 0, 0xffff, 0x8410, 0x4208, 0xc618])
                    for k in range(min(run, w - 3 - x)):
                        px[y * w + x + k] = shade
                    x += run
        return px

    yield "caption-like 119x112", 119, 112, caption_like(119, 112)
    yield "noise 119x112 (worst case)", 119, 112, [rng.randrange(65536) for _ in range(119 * 112)]
    yield "one colour 119x112", 119, 112, [0x07e0] * (119 * 112)
    yield "alternating pixels 119x112", 119, 112, [0xf800 if i % 2 else 0x001f for i in range(119 * 112)]
    yield "pairs 119x112", 119, 112, [0xf800 if (i // 2) % 2 else 0x001f for i in range(119 * 112)]
    yield "one pixel", 1, 1, [0x1234]
    yield "two equal pixels", 2, 1, [0x1234, 0x1234]
    yield "largest 255x255 noise", 255, 255, [rng.randrange(65536) for _ in range(255 * 255)]
    yield "largest 255x255 black", 255, 255, [0] * (255 * 255)
    yield "run of exactly 129, then one", 130, 1, [7] * 129 + [9]
    yield "run of 130", 130, 1, [7] * 130
    yield "128 different, then a run", 131, 1, list(range(128)) + [500, 500, 500]


def why(got, w, h, want, px):
    """What exactly differs, for a failure line."""
    if got is None:
        return "no picture came out"
    if got[:3] != (7, w, h):
        return f"header {got[:3]}, wanted {(7, w, h)}"
    rgba = got[3]
    if len(rgba) != len(want):
        return f"{len(rgba)} bytes, wanted {len(want)}"
    i = next(k for k in range(len(want)) if rgba[k] != want[k])
    wrong = sum(1 for k in range(0, len(want), 4) if rgba[k:k + 4] != want[k:k + 4])
    return (f"{wrong} of {len(want) // 4} pixels differ; first at pixel {i // 4} (stored 0x{px[i // 4]:04x}): "
            f"got {tuple(rgba[i // 4 * 4:i // 4 * 4 + 4])}, wanted {tuple(want[i // 4 * 4:i // 4 * 4 + 4])}")


def check_coding(exe):
    rng = random.Random(20261222)
    failures = 0
    for name, w, h, px in pictures(rng):
        for swapped in (True, False):
            want = expected_rgba(px, swapped)
            packets = packets_of(exe, w, h, swapped, 7, px)
            assert all(len(p) <= 1400 for p in packets), "a packet over 1400 bytes"
            size = sum(len(p) for p in packets)
            for label, order in (("in order", packets), ("reversed", packets[::-1]),
                                 ("shuffled", rng.sample(packets, len(packets)))):
                asm, got = mirror.Assembler(), None
                for p in order:
                    r = asm.add(p)
                    assert not (got and r), "two pictures from one set of packets"
                    got = got or r
                ok = got is not None and got[:3] == (7, w, h) and got[3] == want
                if not ok:
                    failures += 1
                    print(f"FAIL {name} swapped={swapped} {label}: {why(got, w, h, want, px)}")
            if len(packets) > 1:   # one packet missing: no picture
                asm = mirror.Assembler()
                if any(asm.add(p) for p in packets[:1] + packets[2:]):
                    failures += 1
                    print(f"FAIL {name}: a picture came out with a packet missing")
            if swapped:
                print(f"ok   {name}: {len(packets)} packet(s), {size} bytes for {w * h * 2} bytes of pixels")
    return failures


def check_udp(exe):
    """Plays the glasses on this computer: answers hellos, loses the first picture on purpose."""
    rng = random.Random(1)
    token, w, h = "selftesttoken", 119, 112
    first = [rng.choice([0, 0, 0, 0xffff, 0x8410]) for _ in range(w * h)]
    second = [rng.choice([0, 0x07e0]) for _ in range(w * h)]
    glasses = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    glasses.bind(("127.0.0.1", 0))
    glasses.settimeout(0.05)
    port = glasses.getsockname()[1]
    log, state = [], {"seq": 0, "hellos": [], "stop": False, "show": first, "lose": True, "sends": 0, "dirty": False, "answered": 0.0, "mute": False}

    def play():
        # As the firmware does: a picture goes out when the screen changed (a new viewer counts as a change),
        # or when the viewer's hello shows it lacks the latest one 0.4 s after it was sent.
        viewer_has, sent_at, peer = None, 0.0, None
        while not state["stop"]:
            try:
                data, frm = glasses.recvfrom(256)
                prefix = f"VGM1 {token} ".encode()
                if data.startswith(prefix):
                    viewer_has = int(data[len(prefix):])
                    state["hellos"].append(viewer_has)
                    if frm != peer:
                        peer, state["dirty"] = frm, True
                    if time.monotonic() - state["answered"] >= 1 and not state["mute"]:
                        state["answered"] = time.monotonic()
                        glasses.sendto(b"VGK1" + struct.pack("<H", state["seq"]), peer)
            except socket.timeout:
                pass
            missed = viewer_has is not None and viewer_has != state["seq"] and time.monotonic() - sent_at > 0.4
            if peer and (state["dirty"] or missed):
                state["dirty"] = False
                state["seq"] += 1
                sent_at = time.monotonic()
                packets = packets_of(exe, w, h, True, state["seq"], state["show"])
                state["sends"] += 1
                if state["lose"]:        # the first picture: drop a packet from the middle
                    state["lose"] = False
                    packets = packets[:1] + packets[2:]
                for p in packets:
                    glasses.sendto(p, peer)

    threading.Thread(target=play, daemon=True).start()
    viewer = mirror.Viewer(token, "127.0.0.1", port, log=log.append)
    threading.Thread(target=viewer.run, daemon=True).start()
    server = mirror.serve(viewer, 0, 4)
    http_port = server.server_address[1]
    threading.Thread(target=server.serve_forever, daemon=True).start()
    failures = 0

    def frame(after):
        with urllib.request.urlopen(f"http://127.0.0.1:{http_port}/frame?after={after}", timeout=15) as r:
            body = r.read()
            return r.status, body

    status, body = frame(0)
    count, gw, gh = struct.unpack_from("<IHH", body, 0) if status == 200 else (0, 0, 0)
    if not (status == 200 and (gw, gh) == (w, h) and body[8:] == expected_rgba(first, True)):
        failures += 1
        print(f"FAIL udp: first picture wrong (status {status}, {gw}x{gh}); sends={state['sends']} "
              f"hellos={state['hellos'][:12]} glasses_seq={state['seq']} viewer_have={viewer.have} "
              f"viewer_count={viewer.count} log={log}")
    elif state["sends"] < 2:
        failures += 1
        print("FAIL udp: the picture arrived although its first sending lost a packet")
    else:
        print(f"ok   udp: the picture lost on its first sending came on sending {state['sends']}")
    state["show"], state["dirty"] = second, True    # the screen changed
    status, body = frame(count)
    if not (status == 200 and body[8:] == expected_rgba(second, True)):
        failures += 1
        print(f"FAIL udp: the changed picture did not arrive (status {status})")
    else:
        print("ok   udp: a changed picture arrives")
    # Nothing changes on the screen for longer than the viewer's patience: the once-a-second answers must keep
    # it from calling the glasses gone and from asking for the picture again.
    sends, calls = state["sends"], len(log)
    time.sleep(mirror.QUIET_AFTER + 2)
    if not viewer.alive or state["sends"] != sends or len(log) != calls:
        failures += 1
        print(f"FAIL udp: a still screen: alive={viewer.alive} extra sendings={state['sends'] - sends} log={log[calls:]}")
    else:
        print("ok   udp: a still screen costs no pictures and the glasses stay 'there'")
    state["mute"] = True      # the glasses fall silent
    time.sleep(mirror.QUIET_AFTER + 1)
    if viewer.alive:
        failures += 1
        print("FAIL udp: silent glasses still count as there")
    else:
        print("ok   udp: silent glasses are noticed")
    page = urllib.request.urlopen(f"http://127.0.0.1:{http_port}/", timeout=5).read().decode()
    if "<canvas" not in page or "__SCALE__" in page:
        failures += 1
        print("FAIL the page")
    state["stop"] = viewer.stop = True
    server.shutdown()
    return failures


def main():
    with tempfile.TemporaryDirectory() as tmp:
        exe = build(tmp)
        failures = check_coding(exe) + check_udp(exe)
    print("ALL OK" if not failures else f"{failures} FAILED")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
