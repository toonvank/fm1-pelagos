# SPDX-License-Identifier: GPL-3.0-only
"""Verify timbre motion, energy, stereo content and headroom on all patches."""
import numpy as np

def band(x, lo, hi):
    """Level, and the level of the harmonics above the resting filter, 3 to 9 kHz. A centroid would follow the
    beating of the detuned fundamentals instead of the filter."""
    a = x[int(44100*lo):int(44100*hi)]
    freq = np.fft.rfftfreq(len(a), 1 / 44100)
    energy = abs(np.fft.rfft(a * np.hanning(len(a))))**2
    upper = energy[(freq >= 3000) & (freq < 9000)].sum() / energy.sum()
    level = 10 * np.log10(np.mean(a*a))
    return level, level + 10 * np.log10(upper + 1e-12)

data = np.fromfile("out/probe.raw", dtype=np.int32).reshape(12, -1, 2) / 32768
for i, stereo in enumerate(data):
    mono = stereo.mean(axis=1)
    rms, upper = band(mono, .65, 1.12)
    after, bright = band(mono, 1.48, 1.98)
    print(f"  Patch {i+1:2}  {rms:.1f} -> {after:.1f} dBFS   "
          f"upper harmonics {upper:.1f} -> {bright:.1f} dBFS   peak {abs(stereo).max():.2f}")
    assert -36 < rms < -10 and abs(stereo).max() < .96
    assert np.std(stereo[:, 0] - stereo[:, 1]) > .003
    if i in (0, 1, 5, 8, 9, 10):
        assert after > rms + .6 and bright - upper > after - rms + 3
print("PASS  twelve sound levels, stereo width, brass response to pressure")
