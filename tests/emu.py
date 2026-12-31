# SPDX-License-Identifier: GPL-3.0-only
"""Play the real package in fm1-live and check what the firmware remembers, sends and follows.

    python3 tests/emu.py FM1_LIVE [out/pelagos.fwsc]

Saving on both flash chips, the eight setups, another instrument's record, a power cut at every
step of a save, the take, keys that belong to a held button, the scale, ready-made books, HOME that
only explains, and MIDI clock out and in."""
import array, os, re, shutil, struct, subprocess, sys, zlib
from pathlib import Path

LIVE = os.path.abspath(sys.argv[1])
FW = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else "out/pelagos.fwsc")
DIR = Path("out/emu")
(DIR / "work").mkdir(parents=True, exist_ok=True)
AT, SECTOR = 0x95000, 4096
SAVED = struct.Struct("<4B2b3B4B4B2BB4B32B")
failures = 0


def check(ok, what):
    global failures
    failures += not ok
    print("PASS " if ok else "FAIL ", what, flush=True)


def run(ms, keys="", flash=None, cut=None, chip=None, usb=None, listen=False):
    env = dict(os.environ, FM1_BENCH_KEYS=keys)
    if cut:
        env["FM1_FLASH_CUT"] = str(cut)
    args = [LIVE, "--fwsc", FW, "--shot", str(ms), "--lcd-only"]
    if flash:
        args += ["--flash", flash]
    if chip:
        args += ["--flash-chip", chip]
    if listen:
        args += ["--record", "-"]                 # pictures to stdout, sound to work/audio.raw
    if usb is not None:
        args.append("--usb")
        env["FM1_USB_SEND"] = usb
    p = subprocess.run(args, cwd=DIR, env=env, stdout=subprocess.DEVNULL if listen else subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return (p.stdout or "") + p.stderr


def sector(name):
    b = (DIR / name).read_bytes()[AT:AT + SECTOR]
    magic, size, crc = struct.unpack_from("<III", b)
    if magic != 0x53425248 or zlib.crc32(b[12:size]) != crc:
        return None
    found = {}
    for i in range(16):
        at = 32 + 248 * i if i < 8 else size + 8 + 248 * (i - 8)
        key, n = struct.unpack_from("<II", b, at)
        if key:
            found[key] = b[at + 8:at + 8 + n]
    return found


def mine(records, which):
    """The setup `which`, 0 for the wake-up, or None."""
    name = b"PELAGOS" if not which else b"PELAGOS 1-4" if which < 5 else b"PELAGOS 5-8"
    data = (records or {}).get(zlib.crc32(name), b"")
    at = (which - 1) % 4 * SAVED.size if which else 0
    v = data[at:at + SAVED.size]
    if len(v) < SAVED.size or v[0] != 2:
        return None
    f = SAVED.unpack(v)
    return dict(patch=f[1], section=f[2], flags=f[3], octave=f[4], key=f[5], bars=f[6], order=f[7], pages=f[8],
                knob=f[9:13], pulse=f[13:17], air=f[17:19], alone=f[19], chord=f[20:24], book=[f[24 + 4 * i:28 + 4 * i] for i in range(8)])


def extra(records, which):
    """Echo, envelope and vibrato: eight times four bits."""
    name = b"PELAGOS" if not which else b"PELAGOS 1-4" if which < 5 else b"PELAGOS 5-8"
    at = 224 + 4 * ((which - 1) % 4 if which else 0)
    return (records or {}).get(zlib.crc32(name), b"")[at:at + 4]


def take(records):
    parts = [(records or {}).get(zlib.crc32(b"PELAGOS TAKE %d" % i), b"") for i in (1, 2, 3)]
    return b"".join(parts)[:712]


def loudness(begin, end):
    """The loudest sample of the last run between two moments, in ms."""
    a = array.array("h", (DIR / "work/audio.raw").read_bytes())
    part = a[begin * 441 // 10 * 2:end * 441 // 10 * 2]
    return max(map(abs, part)) if part else -1


def tap(ms, button, hold=60):
    return f"{ms}:{button},{ms + hold}:{button}^"


def chord(ms, keys, hold=600):
    return ",".join(f"{ms}:{k},{ms + hold}:{k}^" for k in keys)


BOOK = ",".join([chord(1500, ["D4", "F4", "A4"]), tap(1800, "SEQ"), chord(2300, ["A#3", "D4", "F4"]), tap(2600, "SEQ")])


def saving():
    session = ",".join([BOOK, "3000:e6:3", "3100:e2:9", tap(3200, "ARP"), tap(3400, "GLO"), "3600:SEQ,3700:e2:2,3800:e4:-3,3900:SEQ^",
                        tap(4300, "SAVE"), "4900:SAVE,5000:G3,5150:G3^,5300:SAVE^"])
    for chip in ("puya", "uc25hq80"):
        name = f"{chip}.bin"
        (DIR / name).unlink(missing_ok=True)
        run(5800, session, name, chip=None if chip == "puya" else chip)
        rec = sector(name)
        want = dict(patch=3, flags=1 | 4 | 8 | 16, bars=4, key=-3, pages=2)
        for which in (0, 2):
            got = mine(rec, which)
            check(bool(got) and all(got[k] == v for k, v in want.items()) and got["knob"][0] == 80
                  and got["book"][1] == (58, 62, 65, 255), f"{chip}: {'wake-up' if not which else 'setup 2'} holds sound, pulse, weather and book")
    # after a power cycle: load setup 2 over other settings, save it again as setup 7
    name = "puya.bin"
    run(4600, ",".join(["1500:e6:2", tap(1800, "GLO"), "2200:SAVE,2300:G3,2400:G3^,2500:SAVE^", "3500:SAVE,3600:D#4,3700:D#4^,3800:SAVE^"]), name)
    rec = sector(name)
    check(mine(rec, 7) is None and mine(rec, 2) is not None, "a black key saves nothing")
    run(4600, ",".join(["1500:e6:2", "2200:SAVE,2300:G3,2400:G3^,2500:SAVE^", "3500:SAVE,3600:E4,3700:E4^,3800:SAVE^"]), name)
    rec = sector(name)
    check(mine(rec, 7) == mine(rec, 2), "setup 2 loads after a power cycle; saved again as setup 7 it is the same")
    before = mine(rec, 2)
    shutil.copy(DIR / name, DIR / "look.bin")
    run(7000, "1500:ARP,2400:ARP^,2600:GLO,3500:GLO^,3700:SEQ,4500:SEQ^,4700:PLAY,5600:PLAY^,5700:e2:5,5800:SAVE,6200:SAVE^", "look.bin")
    seen = mine(sector("look.bin"), 0)
    check(bool(seen) and seen["flags"] == mine(rec, 0)["flags"] and seen["pages"] == 2, "holding ARP, GLO, SEQ or PLAY only looks: nothing stops")
    run(4000, "1500:e6:2,2000:SAVE,3000:SAVE^", "look.bin")
    check(mine(sector("look.bin"), 0) == seen, "holding SAVE only looks: nothing is saved")
    run(6200, "1500:e6:1,2200:SAVE,2300:G3,4900:G3^,5000:SAVE^", name)
    rec = sector(name)
    check(mine(rec, 2) != before and mine(rec, 7) == before, "holding a lit key replaces that setup only")
    # another instrument's record
    b = bytearray((DIR / name).read_bytes())
    s = b[AT:AT + SECTOR]
    size = struct.unpack_from("<I", s, 4)[0]
    free = next(i for i in range(8) if not struct.unpack_from("<I", s, 32 + 248 * i)[0])
    struct.pack_into("<II", s, 32 + 248 * free, zlib.crc32(b"OXIDE"), 240)
    s[40 + 248 * free:280 + 248 * free] = bytes(range(240))
    struct.pack_into("<I", s, 8, zlib.crc32(bytes(s[12:size])))
    b[AT:AT + SECTOR] = s
    (DIR / name).write_bytes(b)
    run(2600, "1500:e2:-20," + tap(1700, "SAVE"), name)
    rec = sector(name)
    check((rec or {}).get(zlib.crc32(b"OXIDE")) == bytes(range(240)) and mine(rec, 7) == before, "OXIDE's record and the setups survive a save")
    whole = (DIR / name).read_bytes()
    clean = boots = True
    for cut in range(1, 40):
        (DIR / "cut.bin").write_bytes(whole)
        run(2600, "1500:e2:5," + tap(1700, "SAVE"), "cut.bin", cut=cut)
        now = (DIR / "cut.bin").read_bytes()
        clean &= now[:AT] == whole[:AT] and now[AT + SECTOR:] == whole[AT + SECTOR:]
        out = run(1500, "", "cut.bin").upper()
        boots &= "PANIC" not in out and "CRASH" not in out
        rec = sector("cut.bin")
        if rec and mine(rec, 0) != mine(sector(name), 0):
            break
    check(clean and boots and cut < 39, f"power cut at each of {cut} steps of a save: it starts again, and no other flash is touched")


def takes():
    tune = "3300:D4@90,3400:D4~100,3700:D4^,3800:A4@80,4300:A4^,4400:C5@70,4700:C5^"
    session = ",".join(["1500:e6:3", tap(3000, "REC"), tune, tap(5000, "REC"), "6000:FX,6200:e3:2,6300:e4:3,6400:FX^", "6600:ENV,6800:e2:3,6900:ENV^",
                        "7100:LFO,7300:e2:4,7400:LFO^", tap(7800, "SAVE"), "8300:SAVE,8500:D4,8650:D4^,8800:SAVE^"])
    (DIR / "take.bin").unlink(missing_ok=True)
    run(9400, session, "take.bin")
    first = sector("take.bin")
    kept = take(first)
    check(len(kept) == 712 and kept[0] == 1 and kept[3] == 3 and kept[4] == 1, f"SAVE keeps the take: {kept[3] if kept else 0} notes")
    # 3/16 -> 3/8, repeats 40 -> 70, attack 50 -> 80, vibrato 0 -> 40; stored as the difference from how they come
    check(extra(first, 0) == extra(first, 6) == bytes([(4 ^ 2) << 4, (7 ^ 4) | (8 ^ 5) << 4, 4 << 4, 0]), "and the settings of echo, envelope and vibrato")
    run(6000, tap(5000, "SAVE"), "take.bin", listen=True)
    check(loudness(1500, 4800) > 600 and take(sector("take.bin")) == kept, "after a power cycle the take plays by itself; saved again it is the same")
    run(9000, "1500:EDIT,4000:EDIT^," + tap(8000, "SAVE"), "take.bin", listen=True)
    gone = take(sector("take.bin"))
    check(loudness(7000, 7900) < 60 and gone[:1] == b"\0", "EDIT held for two seconds erases it, also from the flash")


def roles():
    book = ",".join([chord(1500, ["D4", "F4", "A4"]), tap(1800, "SEQ"), chord(2300, ["A#3", "D4", "F4"]), tap(2600, "SEQ")])
    (DIR / "roles.bin").unlink(missing_ok=True)
    run(5400, book + ",3300:SEQ,3800:F3,3950:F3^,4200:SEQ^," + tap(4500, "SAVE"), "roles.bin")
    got = mine(sector("roles.bin"), 0)
    check(bool(got) and got["pages"] == 2 and got["chord"] == got["book"][0] and not got["flags"] & 8, "SEQ held: the first lit key plays the first chord of the book, which goes on resting")
    (DIR / "roles.bin").unlink(missing_ok=True)
    run(4600, ",".join(["1500:PLAY,2000:E4,2150:E4^,2300:PLAY^", "2600:ARP,3000:D4,3100:D4^,3300:ARP^", tap(3600, "SAVE")]), "roles.bin")
    got = mine(sector("roles.bin"), 0)
    check(bool(got) and got["chord"] == (52, 59, 64, 67) and got["pulse"][3] == 5, f"PLAY held: one key finds a chord {got and got['chord']}; ARP held: a key chooses the figure")
    # HOME held: nothing is done, only told
    (DIR / "ask.bin").unlink(missing_ok=True)
    run(6400, ",".join(["1500:HOME", tap(1800, "ARP"), tap(2000, "GLO"), "2200:e6:3,2300:e2:9", tap(2500, "SAVE"), "2800:HOME^", tap(3400, "HOME"), tap(5000, "SAVE")]), "ask.bin")
    got = mine(sector("ask.bin"), 0)
    check(bool(got) and got["flags"] == 1 and got["patch"] == 0 and got["knob"][0] == 62, "HOME held: buttons and knobs only explain themselves")

    # HOME held, then EDIT or SEQ for three seconds; and SEQ alone for three seconds: nothing is erased
    (DIR / "keep.bin").unlink(missing_ok=True)
    run(17200, ",".join([book, tap(3300, "REC"), "3500:D5,3900:D5^", tap(4300, "REC"), "4800:HOME,5100:EDIT,8200:EDIT^,8400:SEQ,11400:SEQ^,11600:HOME^",
                         tap(12000, "HOME"), "12500:SEQ,15600:SEQ^", tap(16300, "SAVE")]), "keep.bin")
    kept = sector("keep.bin")
    check(bool(mine(kept, 0)) and mine(kept, 0)["pages"] == 2 and take(kept)[3] == 1, "HOME with EDIT or SEQ, or SEQ held for three seconds: nothing is erased")
    # SEQ held and EDIT: a tap takes the last chord out, two seconds empty the book
    (DIR / "out.bin").unlink(missing_ok=True)
    run(5400, ",".join([book, "3300:SEQ", tap(3700, "EDIT"), "4000:SEQ^", tap(4500, "SAVE")]), "out.bin")
    got = mine(sector("out.bin"), 0)
    check(bool(got) and got["pages"] == 1 and got["book"][0] == (62, 65, 69, 255), "SEQ held, EDIT tapped: the last chord is out of the book")
    (DIR / "out.bin").unlink(missing_ok=True)
    run(7600, ",".join([book, "3300:SEQ,3700:EDIT,6200:EDIT^,6400:SEQ^", tap(6700, "SAVE")]), "out.bin")
    got = mine(sector("out.bin"), 0)
    check(bool(got) and got["pages"] == 0 and not got["flags"] & 8, "EDIT held as well for two seconds: the book is empty")


def harmony():
    # SEL held: a key is the key note, KNOB2 the scale, KNOB3 the guide. PLAY held: KNOB2 the kind of chord.
    (DIR / "scale.bin").unlink(missing_ok=True)
    run(7000, ",".join(["1500:SCL,1900:D4,2000:D4^,2300:e3:6,2500:e4:2,2800:SCL^", "3100:PLAY,3400:e3:1,3700:A3,3800:A3^,4000:PLAY^",
                        tap(4400, "REC"), "4700:D#4@90,5000:D#4^", tap(5300, "REC"), tap(6000, "SAVE")]), "scale.bin")
    first = sector("scale.bin")
    got = mine(first, 0)
    # D harmonic minor, every key fits, sevenths: saved above the backing, the order and the figure
    check(bool(got) and got["section"] == 1 + 3 * 2 and got["order"] == 3 * 6 and got["pulse"][3] == 1 << 3 | 2 << 6,
          f"SEL held: a key and the knobs choose D harmonic minor; saved {got and (got['section'], got['order'], got['pulse'][3])}")
    check(bool(got) and got["chord"] == (45, 52, 55, 61), f"PLAY held: one key finds A 7, the fifth step of that scale {got and got['chord']}")
    note = struct.unpack_from("<I", take(first), 40)[0] >> 14 & 127
    check(note == 62, f"the guide moves D# onto the scale: recorded as {note}")
    run(4600, "2200:SAVE,2300:A3,2400:A3^,2500:SAVE^", "scale.bin")
    again = sector("scale.bin")
    check(mine(again, 3) == got, "after a power cycle it is still that scale; saved as setup 3 it is the same")
    (DIR / "scale.bin").unlink(missing_ok=True)
    run(3600, ",".join([tap(1500, "SCL"), "1900:SCL,2500:SCL^", tap(2900, "SAVE")]), "scale.bin")
    got = mine(sector("scale.bin"), 0)
    check(bool(got) and got["section"] == 2 and got["order"] == 0, "SEL tapped changes the backing; SEL held only shows the scale")
    # PLAY stays down: a key for a chord, SEQ puts it in the book, and so on
    (DIR / "scale.bin").unlink(missing_ok=True)
    run(6200, ",".join(["1500:PLAY,1900:D4,2000:D4^", tap(2300, "SEQ"), "2700:A#3,2800:A#3^", tap(3100, "SEQ"), "3500:G3,3600:G3^", tap(3900, "SEQ"),
                        "4300:PLAY^", tap(5200, "SAVE")]), "scale.bin")
    got = mine(sector("scale.bin"), 0)
    check(bool(got) and got["pages"] == 3 and got["book"][:3] == [(50, 57, 62, 65), (46, 53, 58, 62), (55, 62, 67, 71)] and not got["flags"] & 8,
          f"PLAY held: a key and SEQ, three times: D minor, Bb major and G major are in the book {got and got['book'][:3]}")
    # the lights of the 27 keys are 14 to 40; D minor pentatonic is D F G A C
    def lights(log):
        found = re.search(r"LEDs lit: \[(.*?)\], glowing: \[(.*?)\]", log)
        return [{int(x) for x in group.split(",") if x.strip() and int(x) >= 14} for group in found.groups()]
    scale = {14 + k for k in range(27) if (53 + k) % 12 in (2, 5, 7, 9, 0)}
    home = {14 + k for k in range(27) if (53 + k) % 12 == 2}
    lit, glowing = lights(run(4200, "1500:SCL,1900:D4,2000:D4^,2300:e3:9,2500:e4:1,2800:SCL^"))
    check(glowing == scale and not lit, f"the guide: the {len(scale)} keys of the scale glow while you play")
    lit, glowing = lights(run(3400, "1500:SCL,1900:D4,2000:D4^,2300:e3:9"))
    check(lit | glowing == set(range(14, 41)) and scale - home <= lit <= scale, "SEL held: every key is lit, those of the scale brightly")
    # the scales and the kinds of chord that came later have their own bits: the 21st scale, and octaves
    (DIR / "scale.bin").unlink(missing_ok=True)
    run(5000, ",".join(["1500:PLAY,1900:e3:11,2200:D4,2300:D4^,2600:PLAY^", "3000:SCL,3300:e3:20,3600:SCL^", tap(4000, "SAVE")]), "scale.bin")
    got = mine(sector("scale.bin"), 0)
    check(bool(got) and got["chord"] == (50, 62, 74, 255) and got["order"] == 3 * 20 and got["flags"] & 32 and got["pulse"][3] >> 3 & 7 == 3,
          f"PLAY held: the twelfth kind of chord is octaves {got and got['chord']}; SEL held: the 21st scale; both are saved")
    run(4600, "2200:SAVE,2300:A3,2400:A3^,2500:SAVE^", "scale.bin")
    check(mine(sector("scale.bin"), 3) == got, "after a power cycle they are still that; saved as setup 3 they are the same")


def ready():
    # SEQ held, KNOB4: a book that is made already, on the steps 1 5 6 4 of the scale. It plays at once.
    major = [(48, 55, 60, 64), (55, 62, 67, 71), (45, 52, 57, 60), (53, 60, 65, 69)]
    minor = [(48, 55, 60, 63), (55, 62, 67, 70), (56, 63, 68, 72), (53, 60, 65, 68)]
    (DIR / "ready.bin").unlink(missing_ok=True)
    run(3600, ",".join(["1500:SEQ,1900:e5:1,2300:SEQ^", tap(2700, "SAVE")]), "ready.bin")
    got = mine(sector("ready.bin"), 0)
    check(bool(got) and got["pages"] == 4 and got["book"][:4] == major and got["flags"] & 8 and got["section"] == 1 + 36,
          f"SEQ held, KNOB4: C, G, A minor and F are in the book and it plays {got and got['book'][:4]}")
    # another scale, and the book is in that scale; sevenths, and its chords are sevenths
    run(3600, ",".join(["1500:SCL,1900:e3:1,2200:SCL^", tap(2700, "SAVE")]), "ready.bin")
    got = mine(sector("ready.bin"), 0)
    check(bool(got) and got["book"][:4] == minor and got["section"] == 1 + 36 and got["order"] == 3,
          f"the scale becomes C minor: the book follows, also after a power cycle {got and got['book'][:4]}")
    run(3600, ",".join(["1500:PLAY,1900:e3:1,2200:PLAY^", tap(2700, "SAVE")]), "ready.bin")
    got = mine(sector("ready.bin"), 0)
    check(bool(got) and got["book"][0] == (48, 55, 58, 63) and got["pages"] == 4, f"sevenths: its first chord is C minor 7 {got and got['book'][0]}")
    # a chord of your own goes in: now the book is yours, and it stays as it is
    run(5200, ",".join([chord(1500, ["D4", "F4", "A4"]), tap(1800, "SEQ"), "2600:SCL,2900:e3:-1,3200:SCL^", tap(3700, "SAVE")]), "ready.bin")
    got = mine(sector("ready.bin"), 0)
    check(bool(got) and got["pages"] == 5 and got["section"] == 1 and got["order"] == 0 and got["book"][0] == (48, 55, 58, 63) and got["book"][4] == (62, 65, 69, 255),
          "a chord of your own is added: the book is yours, and no longer follows the scale")
    # KNOB4 never writes over a book of your own
    run(4200, ",".join(["1500:SEQ,1900:e5:3,2300:SEQ^", tap(3000, "SAVE")]), "ready.bin")
    check(mine(sector("ready.bin"), 0) and mine(sector("ready.bin"), 0)["book"] == got["book"] and mine(sector("ready.bin"), 0)["pages"] == 5,
          "SEQ held, KNOB4, with a book of your own: it is left alone")
    # from the eighth on they have a flag; back to OFF empties the book, and the chord stays
    (DIR / "ready.bin").unlink(missing_ok=True)
    run(3600, ",".join(["1500:SEQ,1900:e5:12,2300:SEQ^", tap(2700, "SAVE")]), "ready.bin")
    got = mine(sector("ready.bin"), 0)
    check(bool(got) and got["pages"] == 8 and got["flags"] & 64 and got["section"] == 1 + 36 * 5 and [c[0] for c in got["book"]] == [48, 53, 47, 52, 45, 50, 55, 48],
          f"the twelfth goes round all seven steps in fifths: eight chords {got and [c[0] for c in got['book']]}")
    run(3600, ",".join(["1500:SEQ,1900:e5:-12,2300:SEQ^", tap(2700, "SAVE")]), "ready.bin")
    got = mine(sector("ready.bin"), 0)
    check(bool(got) and got["pages"] == 0 and not got["flags"] & (8 | 64) and got["section"] == 1 and got["chord"][0] != 255,
          "KNOB4 back to OFF: the book is empty, and the chord that sounded stays")


def usb_in(log):
    return [(int(m[1]), bytes.fromhex(m[2].replace(" ", ""))) for m in re.finditer(r"\[\s*(\d+) ms\] usb in:\s*([0-9A-Fa-f ]+)", log)]


def clock():
    keys = ",".join([chord(3000, ["D4", "F4", "A4"]), tap(3300, "PLAY"), tap(4000, "ARP"), tap(15000, "ARP")])
    seen = usb_in(run(16000, keys, usb="2000:90 3C 40;2050:80 3C 00"))
    ticks = [t for t, m in seen if m == b"\xf8"]
    starts, stops = [t for t, m in seen if m == b"\xfa"], [t for t, m in seen if m == b"\xfc"]
    beat = 60000 / 87 / 24
    late = [t - ticks[0] - i * beat for i, t in enumerate(ticks)] if ticks else [999]
    check(len(starts) == 1 and len(stops) == 1 and abs(len(ticks) - (stops[0] - starts[0]) / beat) < 3
          and max(late) - min(late) < 30, f"leads: start, {len(ticks)} ticks at 87 a minute, stop; each within {max(late) - min(late):.0f} ms")
    # follow 120 a minute: ticks from 4 s, start at 5 s, stop at 11 s
    per = 60000 / 120 / 24
    send = [(4000 + round(i * per), "F8") for i in range(400)] + [(5000, "FA"), (11000, "FC")]
    send.sort(key=lambda e: e[0])
    keys = ",".join([chord(2000, ["D4", "F4", "A4"]), tap(2300, "PLAY"), tap(4600, "ARP"), "13000:e2:1", tap(13400, "SAVE")])
    (DIR / "clock.bin").unlink(missing_ok=True)
    seen = usb_in(run(14200, keys, "clock.bin", usb=";".join(f"{t}:{m}" for t, m in send)))
    got = mine(sector("clock.bin"), 0)
    check(bool(got) and got["pulse"][0] == 120 and not any(m == b"\xf8" for t, m in seen if t > 5200),
          f"follows: takes tempo {got and got['pulse'][0]} from the clock and sends none of its own")


saving()
takes()
roles()
harmony()
ready()
clock()
sys.exit(1 if failures else 0)
