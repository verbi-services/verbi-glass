#!/usr/bin/env python3
"""Log the streaming firmware's serial output and grab one audio tap.

  tap.py PORT SECONDS LOG [TAP_AT_SEC OUT.wav]
Lines go to LOG with timestamps. At TAP_AT_SEC it sends 'r'; the firmware answers with the next 8 s
of exactly the audio it streams (after DC removal and gain), saved as OUT.wav (16 kHz mono 16-bit).
"""
import sys
import time
import wave

import serial

port, secs, log = sys.argv[1], float(sys.argv[2]), sys.argv[3]
tap_at = float(sys.argv[4]) if len(sys.argv) > 4 else None
out = sys.argv[5] if len(sys.argv) > 5 else None

deadline = time.time() + 15
while True:
    try:
        ser = serial.Serial(port, 115200, timeout=0.5)
        break
    except serial.SerialException:
        if time.time() > deadline:
            raise
        time.sleep(0.5)

t0 = time.time()
sent = False
with open(log, "w", buffering=1) as f:
    while time.time() - t0 < secs:
        if tap_at is not None and not sent and time.time() - t0 >= tap_at:
            ser.write(b"r")
            sent = True
        line = ser.readline().decode(errors="replace").rstrip()
        if not line:
            continue
        f.write(f"{time.time() - t0:6.1f}s {line}\n")
        if line.startswith("WAVSTART") and out:
            size = int(line.split()[1])
            data = b""
            end = time.time() + 20
            while len(data) < size and time.time() < end:
                data += ser.read(size - len(data))
            with wave.open(out, "wb") as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(16000)
                w.writeframes(data)
            f.write(f"{time.time() - t0:6.1f}s TAP saved {out}: {len(data)} of {size} bytes\n")
