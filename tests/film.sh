#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Play the demo on the real firmware at the chip's speed and save it as a video.
# film.sh FM1_LIVE [MS]      writes out/demo/pelagos-demo.mp4 and .wav
set -eu
cd "$(dirname "$0")/.."
LIVE=$(realpath "$1"); MS=${2:-162000}
mkdir -p out/demo/work
python3 tests/demo.py > out/demo/keys.txt
cd out/demo
FM1_STRICT=1 FM1_BENCH_KEYS=@keys.txt "$LIVE" --fwsc ../pelagos.fwsc --shot "$MS" --lcd-only --record - 2>shot.log |
    python3 -c '
import sys
i, o = sys.stdin.buffer, sys.stdout.buffer
while i.readline():                       # P6, then size and maximum, then the pixels
    line = i.readline()
    while len(line.split()) < 3: line += i.readline()
    w, h = map(int, line.split()[:2])
    o.write(i.read(w * h * 3))' |
    ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s 240x240 -framerate 62.5 -i - \
        -vf "scale=720:720:flags=neighbor,fps=30" -c:v libx264 -crf 18 -preset fast -pix_fmt yuv420p picture.mp4
ffmpeg -y -loglevel error -f s16le -ar 44100 -ac 2 -i work/audio.raw -af volume=8dB pelagos-demo.wav
ffmpeg -y -loglevel error -i picture.mp4 -i pelagos-demo.wav -c:v copy -c:a aac -b:a 192k -shortest pelagos-demo.mp4
