#!/bin/sh
# Build PELAGOS's FM-1 package: pelagos.fwsc
set -eu
cd "$(dirname "$0")"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
mkdir -p out/chip
python3 tools/waves.py out/chip/waves.h
python3 tools/build.py out/pelagos.fwsc
