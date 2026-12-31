#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The picture of scales and chords for the README, from the real firmware in the emulator:
three screens, and the keys as they are lit while SEL is held.
screens.py FM1_LIVE        writes docs/media/scales.png. Needs Pillow."""
import os
import subprocess
import sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
LIVE = os.path.abspath(sys.argv[1])
SCALE = "2000:SCL,2600:D4,2700:D4^,3200:e3:6"              # hold SEL, D, KNOB2 to harmonic minor
CHORD = SCALE + ",3500:SCL^,3800:PLAY,4100:e3:1,4600:A3,4700:A3^"      # hold PLAY, sevenths, the key A
# Where fm1-live draws the screen and the keys on its picture of the panel
LCD, KEYS = (370, 42, 850, 522), (34, 562, 1246, 798)


def shot(name, ms, keys, panel=False):
    work = ROOT / "out/screens" / name
    (work / "work").mkdir(parents=True, exist_ok=True)
    args = [LIVE, "--fwsc", str(ROOT / "out/pelagos.fwsc"), "--shot", str(ms)] + ([] if panel else ["--lcd-only"])
    subprocess.run(args, cwd=work, env=dict(os.environ, FM1_STRICT="1", FM1_BENCH_KEYS=keys), check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return Image.open(work / "work" / ("panel.ppm" if panel else "lcd.ppm")).convert("RGB")


panel = shot("scale", 5700, "1500:e6:3," + SCALE + ",3600:e4:1", panel=True)
screens = [panel.crop(LCD),
           shot("chord", 5400, "1500:e6:9," + CHORD).resize((480, 480), Image.NEAREST),
           shot("name", 9000, "1500:e6:-1," + CHORD + ",5000:PLAY^").resize((480, 480), Image.NEAREST)]
GAP, WIDE = 8, 3 * 480 + 2 * 8
keys = panel.crop(KEYS)
keys = keys.resize((WIDE, keys.height * WIDE // keys.width), Image.LANCZOS)
sheet = Image.new("RGB", (WIDE, 480 + GAP + keys.height), (13, 17, 23))
for i, screen in enumerate(screens):
    sheet.paste(screen, (i * (480 + GAP), 0))
sheet.paste(keys, (0, 480 + GAP))
sheet.save(ROOT / "docs/media/scales.png", optimize=True)
