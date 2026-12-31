#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""All sixteen pictures on one sheet, from the frames that tests/scenes.c draws with the firmware's
own code. pictures.py FRAMES SHEET.png        Needs numpy and Pillow."""
import sys
import numpy as np
from PIL import Image

frames = np.fromfile(sys.argv[1], np.uint8).reshape(16, -1, 144, 240, 3)
BEST = [1, 2, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 2, 2, 1, 1]          # which frame of each
WIDE, TALL, GAP = 480, 276, 8
sheet = Image.new("RGB", (4 * WIDE + 3 * GAP, 4 * TALL + 3 * GAP), (13, 17, 23))
for i, best in enumerate(BEST):
    picture = Image.fromarray(frames[i, best, :138]).resize((WIDE, TALL), Image.NEAREST)
    sheet.paste(picture, (i % 4 * (WIDE + GAP), i // 4 * (TALL + GAP)))
sheet.save(sys.argv[2], optimize=True)
