# PELAGOS for the M-VAVE FM-1

[![Try in browser](docs/media/try.svg)][emu]
[![Install on FM-1](docs/media/install.svg)](https://toonvank.github.io/fm1-pelagos/install/)
[![Download pelagos.fwsc](docs/media/download.svg)](https://github.com/toonvank/fm1-pelagos/releases/latest/download/pelagos.fwsc)

[![PELAGOS playing in the FM-1 emulator: a storm over a temple, a neon street, a sunset and the film](docs/media/pelagos.gif)][emu]

**Slow analogue brass, a worn piano, thunder, and a film that plays when you stop.** PELAGOS turns
the FM-1 into one instrument for big, slow synthesizer music, inspired by Vangelis. Every sound has
its own moving picture. The FM-1 makes all of it while you play: there are no recordings and no bitmaps.

**[Watch and listen · 2:56](https://toonvank.github.io/fm1-pelagos/)** ·
[Play](#play) · [Install](#install) · [Releases](https://github.com/toonvank/fm1-pelagos/releases) ·
[Builds](https://github.com/toonvank/fm1-pelagos/actions/workflows/firmware.yml)

[emu]: https://joakimeriksson.github.io/fm1-emu/?package=https%3A%2F%2Ftoonvank.github.io%2Ffm1-pelagos%2Fpelagos.fwsc&name=PELAGOS%20v1.0.1#play

- **It plays on without you.** Keep a chord, play a tune, and put it down. After 20 seconds the film
  starts, and PELAGOS goes on from the phrases you just played, moved onto the chord that sounds.
  The keys light up as it plays them.
- **A chord book.** Put up to eight chords in it. It turns the pages by itself, in order, there and
  back, or by chance, in any key.
- **Weather.** Rain on the street, waves under the sunset, wind on the roof. Lightning strikes in the
  picture first, and the thunder arrives after it.
- **The film follows the music.** It cuts when the chord changes and on the bar line.
- **Keys you lean on.** Press harder and the brass opens, the drum rolls, the piano tape bends.

## Play

1. Hold a chord and press **PLAY**. Strings and choir keep it going.
2. Play over it with the whole keyboard. **Press a key harder** and the sound opens up. The seven
   highest keys do not feel pressure.
3. Press **ARP**. A bass pulse starts and follows the chord.
4. Press **GLO** for the weather, and **REC** for a deep boom with lightning.
5. Take your hands off and wait 20 seconds.

**HOME** shows this on the instrument. Press it again for the second page.

| Control | What it does |
|---|---|
| **PRESETS** or **SELECT** | Choose the sound |
| **KNOB1–4** | Swell, tone, backing level, hall |
| **PLAY** | Keep the chord under your fingers. With no keys held, drop it |
| **SEQ** | The chord book, below |
| **ARP** | The bass pulse, on and off |
| **GLO** | The weather, on and off |
| **REC** | One deep boom |
| **SEL** | Backing: strings, strings and choir, or choir |
| **ALGORITHM** | Slide the pitch. It springs back by itself |
| **LFO** | Vibrato while you hold it |
| **ENV** / **FX** | Sustain / tape echo |
| **EDIT** | Next picture |
| **OCT−** / **OCT+** | Move the keys by an octave |
| **SAVE** | Setups, below |

Four buttons have knobs of their own. **Hold the button and turn:**

| Hold | KNOB1 | KNOB2 | KNOB3 | KNOB4 |
|---|---|---|---|---|
| **PLAY** | How often it plays by itself. 0 is never | | | |
| **ARP** | Tempo | Colour | Level | Figure: rolling, heartbeat, climbing, gallop |
| **SEQ** | Bars for each chord | Order | Key, −6 to +6 | |
| **GLO** | Level | Storm: how much thunder | | |

### The chord book

Hold a chord and press **SEQ**: it is in the book. Add up to eight. Then press **SEQ** without
holding any keys, and the book plays. Press it again and the last chord stays. To start over, hold
**SEQ** for two seconds; the screen warns you before the book is emptied. Start the pulse with
**ARP** and it follows each new chord.

### Setups

**Tap SAVE** and PELAGOS wakes up as it is now, with the sound, the chord, the book, the pulse and
the weather. **Hold SAVE** and the first eight white keys become eight setups:

- press a dim key to save there;
- press a lit key to load it;
- hold a lit key for two seconds to replace it. The screen names it first.

Leave the power on until the screen says Saved.

### Sounds and pictures

![Nine pictures: a skyline with fire, an eye, a neon street, a sunset, a roof with doves, a room behind blinds, a piano with photographs, a temple in a storm, and pyramids](docs/media/pictures.png)

| Sound | Picture |
|---|---|
| CITY BRASS | A skyline of refineries. Every note sends up a ball of fire |
| SOLO HORN | An eye. Pressure lights the pupil. One note at a time, with a glide |
| RAIN GLASS | A neon street in the rain. Every note strikes a sign |
| SILK STRINGS | The sun over open water. It sets while you play, in about six minutes. Then come the stars |
| GHOST CHOIR | A roof at night. Every note lets a dove go |
| NIGHT BRASS | Somebody at the keys behind the blinds. The keys on the screen are yours |
| DUSTY PIANO | Photographs under a green lamp. A little out of tune, and pressure bends the tape |
| TIMPANI | A temple under a red planet. Every note feeds a fire. Press harder for a roll |

**EDIT** also reaches the pyramids. The film has scenes that you will not see anywhere else.

### MIDI

USB and the MIDI jack both work, on every channel: notes, polyphonic and channel pressure, pitch
bend, program changes 1–8, modulation (CC 1), swell (CC 11), sustain (CC 64), tone (CC 74) and
hall (CC 91).

**Clock.** Send PELAGOS a MIDI clock and the pulse and the book follow it, with start and stop.
Without one it is the leader: it sends clock, start and stop over USB while the pulse or the book runs.

## Install

> PELAGOS has been tested in the [FM-1 emulator](https://github.com/joakimeriksson/fm1-emu). It has
> **not been confirmed on a real FM-1 yet**. It uses the same drivers and the same update loader as
> [OXIDE](https://github.com/toonvank/fm1-oxide).

It replaces the firmware that is on the FM-1 now, so save your sounds and recordings elsewhere first.
PELAGOS cannot open the projects, patches or samples of other firmwares, and they cannot open its setups.

**In the browser** (desktop Chrome or Edge)

1. Close other programs that use MIDI. Connect the FM-1 with a USB data cable and switch it on.
2. Open the **[installer](https://toonvank.github.io/fm1-pelagos/install/)**, press the button and allow MIDI.
3. Check that it names your FM-1, and confirm. Leave the cable in until the FM-1 starts again.

**From the command line,** with this repository and
[pelagos.fwsc](https://github.com/toonvank/fm1-pelagos/releases/latest/download/pelagos.fwsc):

```sh
pip install mido python-rtmidi
python3 tools/fm1_install.py pelagos.fwsc
```

**If it stops half way,** leave the FM-1 connected and install again. It waits in update mode until
the install is complete.

**If it does not start,** hold **OCT−** while you switch it on, until the screen says PELAGOS USB
RESCUE. Then install again.

**To go back,** install another firmware the same way. For M-VAVE's original, press **Back to official V15**
on the [Firmware Hub](https://thefirmwarehub.com/).
PELAGOS leaves the saved settings of OXIDE and others that share this memory as they are.

Every release has a `SHA256SUMS` file. The package was built and signed by GitHub from this source;
check that with
`gh attestation verify pelagos.fwsc --repo toonvank/fm1-pelagos --signer-repo zvenson/fm1-build`.

## Build

On Linux, x86-64, with Python 3.9 or later:

```sh
sh tools/get_toolchain.sh
git clone --depth 1 --branch AC79NN_SDK_V1.2.1_2023-12-13 \
  https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git "$HOME/fw-AC79_AIoT_SDK"
./build_chip.sh                 # out/pelagos.fwsc
./tests/run.sh                  # sound and playing, on the computer. Needs a C compiler and numpy
```

With [fm1-emu](https://github.com/joakimeriksson/fm1-emu) built as well:

```sh
python3 tests/emu.py /path/to/fm1-live     # saving, power cuts, both flash chips, MIDI clock
sh tests/film.sh /path/to/fm1-live         # the demo video, from the real firmware
```

| File | What is in it |
|---|---|
| [`pelagos/sound.h`](pelagos/sound.h) | The voices, the backing and the mix |
| [`pelagos/pulse.h`](pelagos/pulse.h) | The clock, the chord book and the bass |
| [`pelagos/alone.h`](pelagos/alone.h) | What it remembers of you, and how it plays on |
| [`pelagos/weather.h`](pelagos/weather.h) | Rain, waves, wind and thunder |
| [`pelagos/scenes.h`](pelagos/scenes.h) | The pictures and the film |
| [`pelagos/standalone.c`](pelagos/standalone.c) | The panel, the screen, MIDI and saving |

## Licence

GPL-3.0-only. The drivers, updater and build tools come from Felucca, Dinghy, SLOOP and others; see
[LICENSING.md](LICENSING.md) and keep its credits. PELAGOS is an independent project. It is not
connected to M-VAVE, or to the composers and films that inspired it, and uses none of their material.
