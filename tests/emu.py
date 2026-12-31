# SPDX-License-Identifier: GPL-3.0-only
"""Play the real package in fm1-live and check what the firmware remembers, sends and follows.

    python3 tests/emu.py FM1_LIVE [out/pelagos.fwsc]

Saving on both flash chips, the eight setups, another instrument's record, a power cut at every
step of a save, MIDI clock out and in."""
import os, re, shutil, struct, subprocess, sys, zlib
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


def run(ms, keys="", flash=None, cut=None, chip=None, usb=None):
    env = dict(os.environ, FM1_BENCH_KEYS=keys)
    if cut:
        env["FM1_FLASH_CUT"] = str(cut)
    args = [LIVE, "--fwsc", FW, "--shot", str(ms), "--lcd-only"]
    if flash:
        args += ["--flash", flash]
    if chip:
        args += ["--flash-chip", chip]
    if usb is not None:
        args.append("--usb")
        env["FM1_USB_SEND"] = usb
    p = subprocess.run(args, cwd=DIR, env=env, capture_output=True, text=True)
    return p.stdout + p.stderr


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
clock()
sys.exit(1 if failures else 0)
