#!/usr/bin/env python3
"""Send a 16 kHz mono 16-bit WAV to Verbi over the live socket, the way the glasses do:
the open-ended WAV header, then 100 ms binary frames at real-time pace, then {"type":"end"}.
Prints each transcript segment, the billed seconds, and the final frame's totals.

  VERBI_KEY=... ws_send.py URL FILE.wav [--fast]
  URL e.g. wss://live.verbi.services/v1/transcribe
"""
import asyncio
import json
import os
import sys
import time
import wave

import websockets

WAV = (b"RIFF\xff\xff\xff\xffWAVEfmt \x10\x00\x00\x00"
       b"\x01\x00\x01\x00\x80>\x00\x00\x00}\x00\x00\x02\x00\x10\x00"
       b"data\xff\xff\xff\xff")
CHUNK = 3200   # 100 ms of 16 kHz PCM16


async def main(url: str, path: str, fast: bool) -> None:
    with wave.open(path) as w:
        assert (w.getframerate(), w.getnchannels(), w.getsampwidth()) == (16000, 1, 2), "need 16 kHz mono 16-bit"
        pcm = w.readframes(w.getnframes())
    t0 = time.monotonic()
    async with websockets.connect(url) as ws:
        await ws.send(json.dumps({"type": "start", "api_key": os.environ["VERBI_KEY"]}))
        await ws.send(WAV)

        async def pump():
            for i in range(0, len(pcm), CHUNK):
                await ws.send(pcm[i:i + CHUNK])
                if not fast:
                    await asyncio.sleep(0.1)
            await ws.send(json.dumps({"type": "end"}))

        sender = asyncio.ensure_future(pump())
        async for msg in ws:
            f = json.loads(msg)
            t = time.monotonic() - t0
            if f.get("mark_before"):   # the end mark of the utterance before, sent once the speech after it is heard
                print(f"[{t:5.1f}s] end mark of the utterance above: {f['mark_before']}")
            if f["type"] == "transcript":
                for s in f.get("segments", []):
                    print(f"[{t:5.1f}s] {s['start']:6.2f}-{s['end']:6.2f} billed={s.get('billed_speech_sec')} : {s['text']}")
            elif f["type"] == "event":
                extra = f" dur={f['duration_sec']}" if "duration_sec" in f else ""
                print(f"[{t:5.1f}s] EVENT {f['edge']:5} {f['kind']} id={f['id']} t={f['t']}{extra}")
            elif f["type"] in ("final", "error"):
                print(f"[{t:5.1f}s] {f['type']}: " + json.dumps({k: v for k, v in f.items() if k != 'segments'}))
                break
        sender.cancel()


if __name__ == "__main__":
    asyncio.run(main(sys.argv[1], sys.argv[2], "--fast" in sys.argv))
