#!/usr/bin/env python3
"""Log the glasses' serial output with timestamps: serial_log.py PORT SECONDS OUT.log [SEC:CHAR ...]
(each SEC:CHAR sends one command character at that second, e.g. 240:p)"""
import sys, time
import serial
port, secs, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
sends = sorted((float(a.split(':')[0]), a.split(':')[1].encode()) for a in sys.argv[4:])
deadline = time.time() + 15
while True:
    try:
        s = serial.Serial(port, 115200, timeout=1); break
    except serial.SerialException:
        if time.time() > deadline: raise
        time.sleep(0.5)
t0 = time.time()
with open(out, "w", buffering=1) as f:
    while time.time() - t0 < secs:
        while sends and time.time() - t0 >= sends[0][0]:
            s.write(sends.pop(0)[1])
        line = s.readline().decode(errors="replace").rstrip()
        if line:
            f.write(f"{time.time() - t0:6.1f}s {line}\n")
