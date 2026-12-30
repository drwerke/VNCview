#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# Host tests of src/: unit tests, protocol tests against a fake server, interop with ivncd if present.
set -e
cd "$(dirname "$0")"
BUILD=${BUILD:-$PWD/build}
mkdir -p "$BUILD"
CC=${CC:-gcc}
CFLAGS="-std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I../src"
# shellcheck disable=SC2086
$CC $CFLAGS -o "$BUILD/unit" unit.c ../src/*.c -lz -lpthread
# shellcheck disable=SC2086
$CC $CFLAGS -o "$BUILD/vvtest" vvtest.c ../src/*.c -lz -lpthread
"$BUILD/unit"
PYTHONDONTWRITEBYTECODE=1 python3 test_rfb.py "$BUILD"
PYTHONDONTWRITEBYTECODE=1 python3 interop.py "$BUILD"
