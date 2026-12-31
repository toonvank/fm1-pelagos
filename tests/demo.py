# SPDX-License-Identifier: GPL-3.0-only
"""Write the demo performance as an emulator script (FM1_BENCH_KEYS) to stdout.

An original slow piece in D minor: drums in a storm, brass that a choir joins, one voice under the
northern lights, and a chord book. Two bars of glass are recorded with REC; they repeat, and move
along with the chords of the book. A reed becomes the second layer. After the last note nobody
touches the panel: the film starts, and PELAGOS goes on by itself from the melody that it heard.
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


def keep(ms, keys):
    """Change the backing: one octave down, softly, PLAY, and back up."""
    press(ms - 260, "OCTDN")
    for i, key in enumerate(keys):
        note(ms + i * 45, key, 1000 - i * 45, 48)
    press(ms + 620, "PLAY")
    press(ms + 1100, "OCTUP")


def knob(ms, encoder, clicks):
    at(ms, f"e{encoder}:{clicks}")


def with_button(ms, button, key):
    """Hold a button and press one of its lit keys."""
    at(ms - 420, button)
    press(ms, key, 120)
    at(ms + 260, button + "^")


# The key names are one octave above what sounds here.
D_MINOR = ["D4", "A4", "C5", "F5"]
B_FLAT = ["A#3", "F4", "C5", "D5"]
G_MINOR = ["G3", "D4", "A#4", "F5"]
A_SUS = ["A3", "E4", "G4", "D5"]

def shift(ms, notes):
    for start, key, length, velocity, swell in notes:
        note(ms + start, key, length, velocity, swell)


# 1. TIMPANI in a storm. GLO held and a key: lightning strikes there
knob(1500, 6, 7)
press(1700, "GLO")
at(1900, "GLO")                              # hold GLO and turn KNOB2: more thunder
for i in range(12):
    knob(2000 + i * 30, 3, 1)
at(2550, "GLO^")
press(2700, "OCTDN")
shift(3100, [(0, "D4", 700, 112, None), (700, "A4", 500, 84, None), (1200, "A4", 400, 92, None), (1600, "D4", 1200, 120, None),
             (2900, "F4", 500, 92, None), (3400, "E4", 500, 96, None), (3900, "D4", 2500, 70, 124), (4700, "A4", 1700, 60, 118)])
with_button(9950, "GLO", "D5")
note(10250, "D4", 2000, 126)
press(12200, "OCTUP")

# 2. NEW WORLD over a kept chord: lean on the brass and the choir stands up
knob(12600, 6, 3)
keep(13300, D_MINOR)
shift(15200, [(0, "D4", 1900, 66, 118), (2000, "A4", 2500, 78, 124), (4600, "G4", 700, 70, None), (5300, "E4", 1500, 62, 104)])
keep(22500, B_FLAT)
shift(24100, [(0, "F4", 2300, 70, 118), (60, "C5", 2240, 74, 120), (2400, "A#4", 900, 72, None), (3300, "A4", 2300, 76, 124),
              (3340, "D4", 2260, 60, 104)])

# 3. ICE VOICE: every note begins before the last one ends, so she glides
knob(30300, 6, -1)
keep(30900, G_MINOR)
shift(32700, [(0, "D5", 1600, 60, 104), (1500, "C5", 700, 62, None), (2100, "A#4", 900, 60, 84), (2900, "D5", 1100, 70, None),
              (3900, "F5", 2500, 82, 124)])
keep(40000, A_SUS)
shift(41700, [(0, "E5", 1500, 70, 100), (1400, "D5", 700, 64, None), (2000, "A4", 1500, 60, 96), (3400, "C5", 900, 66, None),
              (4200, "D5", 2300, 72, 118)])

# 4. RAIN GLASS: four chords go into the book with SEQ. REC keeps two bars of glass
knob(48400, 6, -7)
press(48700, "OCTDN")
for page, keys in enumerate([D_MINOR, B_FLAT, G_MINOR, A_SUS]):
    ms = 49200 + page * 1500
    for i, key in enumerate(keys):
        note(ms + i * 40, key, 1150 - i * 40, 50)
    press(ms + 700, "SEQ")
press(55100, "OCTUP")
press(55500, "ARP")
with_button(56200, "ARP", "F3")              # the first figure
knob(56600, 0, 11)                           # SELECT: the picture that draws what is played
press(56900, "REC")
START = 57300
press(START, "SEQ")
BAR = 60000 / 87 * 4
EIGHTH = BAR / 8


def bar(n):
    return START + n * BAR


for i, key in enumerate(["D5", "A4", "F4", "A4", "E5", "A4", "F4", "A4", "F5", "D5", "A4", "D5", "E5", "D5", "A4", "F4"]):
    note(bar(0) + 60 + i * EIGHTH, key, EIGHTH * .8, 104 if i % 4 == 0 else 74)
press(bar(2) + 40, "REC", 70)
# it goes on alone over the second chord; then CITY BRASS on top
knob(bar(3) + 1200, 6, -2)
shift(bar(4), [(0, "A#4", 2500, 84, 124), (40, "D4", 2460, 74, 112)])
shift(bar(5), [(0, "A4", 1250, 82, 118), (1300, "G4", 1300, 78, 112)])
shift(bar(6), [(60, "E4", 2300, 76, 116)])
shift(bar(7), [(-200, "C#5", 2700, 86, 126)])
# the second layer: a reed, for two bars; the lights behind a wet window
knob(bar(8) - 60, 6, 8)
press(bar(8) + 40, "REC", 60)
knob(bar(8) + 160, 0, 4)
shift(bar(8), [(330, "D5", 1700, 76, 112), (1950, "F5", 650, 74, None), (2550, "E5", 1300, 78, 104), (3800, "A4", 1400, 70, 96)])
press(bar(10) + 40, "REC", 70)
# DEEP BELLS over all of it; lean on the second and it turns to metal
knob(bar(11) + 300, 6, 3)
shift(bar(12), [(0, "G4", 2600, 96, None)])
shift(bar(13), [(0, "D5", 2700, 90, 120)])
shift(bar(14), [(0, "E4", 2600, 100, None), (1380, "A4", 1300, 84, None)])
# the last chord, and the take rests
knob(bar(15) + 700, 6, -11)
press(bar(16) - 200, "EDIT")
with_button(bar(16), "GLO", "A3")
shift(bar(16) + 420, [(0, "F3", 5000, 78, 125), (0, "D4", 5000, 84, 125), (0, "A4", 5000, 88, 125), (1300, "D5", 2600, 88, 126)])

events.sort(key=lambda e: e[0])
print(",".join(f"{ms}:{what}" for ms, what in events))
