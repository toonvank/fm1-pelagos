#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
set -eu
cd "$(dirname "$0")/.."
mkdir -p out/chip
python3 tools/waves.py out/chip/waves.h
${CC:-cc} -O2 -std=c11 -ffp-contract=off -fno-builtin -Wall -Wextra -Werror \
    -Wdouble-promotion -Wfloat-conversion -Iout/chip -Ipelagos \
    tests/check.c -o out/check
./out/check
python3 tests/levels.py
