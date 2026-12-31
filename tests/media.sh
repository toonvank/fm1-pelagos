#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# After tests/film.sh: the pictures in docs/media, cut from that recording. Needs FFmpeg.
set -eu
cd "$(dirname "$0")/.."
IN=out/demo/picture.mp4; TO=docs/media
# START:LENGTH of each piece, in seconds
CUTS=${CUTS:-"9.3:2 17.4:1.8 34:1.8 76:1.8 104.6:1.8 108:1.8 117.6:2 134.2:1.8 151:1.6 162.5:1.8"}
N=0; F=; L=
for c in $CUTS; do
    F="$F[0:v]trim=start=${c%:*}:duration=${c#*:},setpts=PTS-STARTPTS,fps=12,scale=240:240:flags=neighbor[v$N];"; L="$L[v$N]"; N=$((N + 1))
done
ffmpeg -y -loglevel error -i "$IN" -filter_complex \
    "$F${L}concat=n=$N:v=1,scale=480:480:flags=neighbor,split[a][b];[a]palettegen=max_colors=200:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle" \
    "$TO/pelagos.gif"
ffmpeg -y -loglevel error -i out/demo/pelagos-demo.mp4 -c:v libx264 -crf "${CRF:-24}" -preset slow -tune animation -pix_fmt yuv420p \
    -c:a copy -movflags +faststart "$TO/pelagos-demo.mp4"
ffmpeg -y -loglevel error -ss "${POSTER:-9.84}" -i "$IN" -frames:v 1 "$TO/poster.png"
ls -la "$TO"
