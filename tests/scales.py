#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The short film of scales, chords and ready-made books for the README, from the real firmware in
the emulator: the screen, the keys with their lights, and a line that says what the hands do.
scales.py FM1_LIVE        writes docs/media/scales.gif. Needs Pillow, FFmpeg and DejaVu Sans."""
import os
import subprocess
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
LIVE = os.path.abspath(sys.argv[1])
# Where fm1-live draws the screen and the keys on its picture of the panel
LCD, KEYS = (370, 42, 850, 522), (34, 562, 1246, 798)
FIRST, LAST, EVERY = 1800, 27400, 5                         # ms; a frame of the emulator is 16 ms

events = ["1500:e6:3", "2200:SCL", "3400:D4", "3550:D4^"]
events += [f"{4800 + 350 * i}:e3:1" for i in range(6)]      # KNOB2: six scales on, to harmonic minor
events += ["7500:e4:1", "8300:e4:1", "9200:SCL^"]           # KNOB3: LIT, then FIT
for i, key in enumerate(["D4", "D#4", "E4", "F4", "F#4", "G4", "G#4", "A4"]):
    events += [f"{9500 + 350 * i}:{key}@90", f"{9800 + 350 * i}:{key}^"]
events += ["12700:PLAY", "13100:D4", "13250:D4^", "14000:G3", "14150:G3^", "14900:A3", "15050:A3^", "15800:A#3", "15950:A#3^",
           "16800:e3:1", "17700:A3", "17850:A3^", "18700:PLAY^",
           "20600:SEQ", "21500:e5:1", "23000:e5:6", "24500:SEQ^"]   # KNOB4: the book 1 5 6 4, then 1 6 3 7
SAYS = [(1800, "Hold SEL", "The keys of the scale\nlight up."), (3300, "Press a key", "The scale starts there."),
        (4700, "Turn KNOB2", "One of 24 scales."), (7400, "Turn KNOB3", "The guide: light the\nscale, or make every\nkey fit."),
        (9200, "Play", "FIT: every key plays\na note of the scale."), (12500, "Hold PLAY,\npress a key", "The chord that the\nscale has on that key."),
        (16700, "Turn KNOB2", "Twelve kinds, from\ntriads to thirteenths."), (18700, "Let go", "The screen names\nevery chord."),
        (20500, "Hold SEQ,\nturn KNOB4", "A ready-made book,\nin your scale and\nyour kind of chord."), (24500, "Let go", "It plays. Change the\nscale, and it follows.")]

work = ROOT / "out/scales"
(work / "work").mkdir(parents=True, exist_ok=True)
emulator = subprocess.Popen([LIVE, "--fwsc", str(ROOT / "out/pelagos.fwsc"), "--shot", str(LAST), "--record", "-"], cwd=work,
                            env=dict(os.environ, FM1_STRICT="1", FM1_BENCH_KEYS=",".join(events)),
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
WIDE, GAP = 960, 8
keys_tall = (KEYS[3] - KEYS[1]) * WIDE // (KEYS[2] - KEYS[0])
TALL = 480 + GAP + keys_tall
TALL += TALL % 2
ffmpeg = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{WIDE}x{TALL}",
                           "-framerate", str(1000 / 16 / EVERY), "-i", "-", "-filter_complex",
                           "split[a][b];[a]palettegen=max_colors=128:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle",
                           str(ROOT / "docs/media/scales.gif")], stdin=subprocess.PIPE)
big = ImageFont.truetype("DejaVuSans-Bold.ttf", 44)
small = ImageFont.truetype("DejaVuSans.ttf", 30)
stream, count = emulator.stdout, 0
while stream.readline():                                    # P6, then the size and the maximum, then the pixels
    head = stream.readline()
    while len(head.split()) < 3:
        head += stream.readline()
    w, h = map(int, head.split()[:2])
    pixels = stream.read(w * h * 3)
    ms, count = count * 16, count + 1
    if ms < FIRST or count % EVERY:
        continue
    panel = Image.frombytes("RGB", (w, h), pixels)
    frame = Image.new("RGB", (WIDE, TALL), (13, 17, 23))
    frame.paste(panel.crop(LCD), (0, 0))
    frame.paste(panel.crop(KEYS).resize((WIDE, keys_tall), Image.LANCZOS), (0, 480 + GAP))
    does, why = [(a, b) for at, a, b in SAYS if at <= ms][-1]
    draw = ImageDraw.Draw(frame)
    draw.multiline_text((520, 120), does, font=big, fill=(244, 246, 250), spacing=10)
    draw.multiline_text((520, 140 + 58 * (1 + does.count("\n"))), why, font=small, fill=(152, 162, 176), spacing=10)
    ffmpeg.stdin.write(frame.tobytes())
ffmpeg.stdin.close()
sys.exit(ffmpeg.wait() or emulator.wait())
