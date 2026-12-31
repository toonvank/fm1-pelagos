# SPDX-License-Identifier: GPL-3.0-only
"""Write the demo performance as an emulator script (FM1_BENCH_KEYS) to stdout.

An original slow piece in D minor: drums in a storm, brass over a kept chord, the piano, and a
chord book that turns its own pages under the pulse. After the last note nobody touches the panel.
The film starts, and PELAGOS goes on by itself from the melody that it heard.
"""
events = []


def at(ms, what):
    events.append((int(ms), what))


def press(ms, name, hold=90):
    at(ms, name)
    at(ms + hold, name + "^")


def note(ms, key, length, velocity=80, swell=None):
    """swell: press harder after a third of the note, ease off near its end."""
    at(ms, f"{key}@{velocity}")
    if swell:
        at(ms + length * .30, f"{key}~{(velocity + swell) // 2}")
        at(ms + length * .48, f"{key}~{swell}")
        at(ms + length * .82, f"{key}~{velocity}")
    at(ms + length, key + "^")


def keep(ms, keys, boom=False):
    """Change the backing: one octave down, softly, PLAY, and back up."""
    press(ms - 260, "OCTDN")
    if boom:
        press(ms, "REC")
    for i, key in enumerate(keys):
        note(ms + i * 45, key, 1000 - i * 45, 48)
    press(ms + 620, "PLAY")
    press(ms + 1100, "OCTUP")


def knob(ms, encoder, clicks):
    at(ms, f"e{encoder}:{clicks}")


# The key names are one octave above what sounds here.
D_MINOR = ["D4", "A4", "C5", "F5"]
B_FLAT = ["A#3", "F4", "C5", "D5"]
G_MINOR = ["G3", "D4", "A#4", "F5"]
A_SUS = ["A3", "E4", "G4", "D5"]

def shift(ms, notes):
    for start, key, length, velocity, swell in notes:
        note(ms + start, key, length, velocity, swell)


# 1. TIMPANI in a storm
knob(1500, 6, 7)
press(1700, "GLO")
at(1900, "GLO")                              # hold GLO and turn KNOB2: more thunder
for i in range(12):
    knob(2000 + i * 30, 3, 1)
at(2500, "GLO^")
press(2600, "OCTDN")
shift(3000, [(0, "D4", 700, 112, None), (700, "A4", 500, 84, None), (1200, "A4", 400, 92, None), (1600, "D4", 1200, 120, None),
             (2900, "F4", 500, 92, None), (3400, "E4", 500, 96, None), (3900, "D4", 3100, 70, 124), (5150, "A4", 1850, 60, 118)])
press(9700, "REC")
note(10050, "D4", 2200, 126)
press(12300, "OCTUP")

# 2. CITY BRASS over a kept chord
knob(12500, 6, -7)
keep(13100, D_MINOR)
shift(15000, [(0, "D4", 1900, 66, 112), (2000, "A4", 2500, 78, 120), (4600, "G4", 700, 70, None), (5300, "E4", 1500, 62, 96)])
keep(22300, B_FLAT)
shift(23900, [(0, "F4", 2300, 70, 116), (60, "C5", 2240, 74, 118), (2400, "A#4", 900, 72, None), (3300, "A4", 2100, 76, 122),
              (3340, "D4", 2060, 60, 96)])

# 3. DUSTY PIANO: slow, two hands, every note left to ring
knob(29400, 6, 6)
keep(30100, B_FLAT)
shift(32000, [(0, "A#3", 2700, 58, None), (40, "F4", 2600, 50, None), (600, "D5", 1500, 76, None), (1650, "C5", 800, 64, None),
              (2350, "D5", 700, 60, None), (3000, "F5", 1900, 84, None), (3030, "G3", 2500, 56, None), (3080, "D4", 2400, 48, None),
              (4700, "D5", 900, 66, None), (5450, "A#4", 1500, 60, None)])
keep(39300, A_SUS)
shift(41100, [(0, "A3", 3000, 60, None), (30, "E4", 2900, 50, None), (500, "G4", 900, 66, None), (1200, "A4", 900, 70, None),
              (1900, "D5", 1500, 82, None), (3100, "E5", 1700, 74, None), (4500, "C5", 500, 58, None), (4900, "A4", 1900, 64, None)])

# 4. NIGHT BRASS: four chords go into the book with SEQ, then it plays them, two bars each
knob(48300, 6, -1)
press(48600, "OCTDN")
for page, keys in enumerate([D_MINOR, B_FLAT, G_MINOR, A_SUS]):
    ms = 49100 + page * 1500
    for i, key in enumerate(keys):
        note(ms + i * 40, key, 1150 - i * 40, 50)
    press(ms + 700, "SEQ")
press(55000, "OCTUP")
press(55700, "ARP")
START = 56100
press(START, "SEQ")
BAR = 60000 / 87 * 4


def bar(n):
    return START + n * BAR


shift(bar(1), [(0, "D4", 2300, 70, 112)])
shift(bar(2), [(60, "D4", 2300, 72, 112)])
shift(bar(3), [(-200, "F4", 1300, 78, 118), (1150, "A4", 1500, 84, 124)])
at(bar(3) + 1300, "ARP")                     # hold ARP and turn KNOB2: the pulse opens
for i in range(12):
    knob(bar(3) + 1400 + i * 100, 3, 1)
at(bar(3) + 2700, "ARP^")
press(bar(4), "REC")
shift(bar(4), [(0, "A#4", 2500, 88, 126), (40, "D4", 2460, 74, 112)])
shift(bar(5), [(0, "A4", 1250, 82, 118), (1300, "G4", 1300, 78, 112)])
shift(bar(6), [(60, "E4", 2300, 76, 116)])
shift(bar(7), [(-200, "C#5", 2600, 86, 126)])
press(bar(8), "REC")
shift(bar(8), [(0, "F3", 5200, 78, 125), (0, "D4", 5200, 84, 125), (0, "A4", 5200, 88, 125), (1400, "D5", 2600, 88, 126)])

events.sort(key=lambda e: e[0])
print(",".join(f"{ms}:{what}" for ms, what in events))
