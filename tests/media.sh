#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# After tests/run.sh and tests/film.sh: everything in docs/media, cut from that recording. Needs
# FFmpeg, a C compiler, numpy and Pillow.
set -eu
cd "$(dirname "$0")/.."
IN=out/demo/picture.mp4; TO=docs/media
# START:LENGTH of each piece, in seconds
CUTS=${CUTS:-"8.9:2.1 17.2:1.9 36.4:2 60:2.2 69.6:1.9 81.6:1.9 92.6:1.9 128.4:1.9 143:1.6 147.9:1.5 154.6:1.8 171:1.6"}
N=0; F=; L=
for c in $CUTS; do
    F="$F[0:v]trim=start=${c%:*}:duration=${c#*:},setpts=PTS-STARTPTS,fps=12,scale=240:240:flags=neighbor[v$N];"; L="$L[v$N]"; N=$((N + 1))
done
ffmpeg -y -loglevel error -i "$IN" -filter_complex \
    "$F${L}concat=n=$N:v=1,scale=480:480:flags=neighbor,split[a][b];[a]palettegen=max_colors=200:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle" \
    "$TO/pelagos.gif"
ffmpeg -y -loglevel error -i out/demo/pelagos-demo.mp4 -c:v libx264 -crf "${CRF:-24}" -preset slow -tune animation -pix_fmt yuv420p \
    -c:a copy -movflags +faststart "$TO/pelagos-demo.mp4"
ffmpeg -y -loglevel error -ss "${POSTER:-10.10}" -i "$IN" -frames:v 1 "$TO/poster.png"
# The card for the Firmware Hub, and one minute: a storm, brass and a choir, one voice, a tune that
# REC keeps and that moves with the chords, and what it does when it is left alone
ffmpeg -y -loglevel error -i "$TO/poster.png" -vf scale=240:240:flags=neighbor -frames:v 1 "$TO/card.png"
M=out/demo/pelagos-demo.mp4
ffmpeg -y -loglevel error -ss 2.6 -t 9.5 -i $M -ss 14.9 -t 7.9 -i $M -ss 32.5 -t 7.7 -i $M -ss 57.1 -t 17.2 -i $M -ss 126.6 -t 14 -i $M -filter_complex \
    "[0:v][1:v]xfade=duration=0.5:offset=9[a];[a][2:v]xfade=duration=0.5:offset=16.4[b];[b][3:v]xfade=duration=0.5:offset=23.6[c];[c][4:v]xfade=duration=0.5:offset=40.3,fade=t=out:st=51.9:d=2.4[v];\
[0:a][1:a]acrossfade=d=0.5[e];[e][2:a]acrossfade=d=0.5[f];[f][3:a]acrossfade=d=0.5[g];[g][4:a]acrossfade=d=0.5,afade=t=out:st=51.3:d=3[s]" \
    -map "[v]" -map "[s]" -c:v libx264 -crf "${CRF:-24}" -preset slow -tune animation -pix_fmt yuv420p -c:a aac -b:a 192k -movflags +faststart "$TO/pelagos-minute.mp4"
${CC:-cc} -O2 -w -fno-builtin -Iout/chip -Ipelagos -Ifirmware/gen -Ifirmware/src -Ifirmware -Ifirmware/hal tests/scenes.c -o out/scenes
./out/scenes 4000 6001 1000 > out/scenes.raw
python3 tests/pictures.py out/scenes.raw "$TO/pictures.png"
ls -la "$TO"
