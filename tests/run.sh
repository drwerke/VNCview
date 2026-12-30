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
# H.264: with the host FFmpeg libraries (tools/build_ffmpeg.sh host) the software decoder is built and tested,
# without them its tests are skipped.
TC=${TC:-../../legacygram/toolchain}
FFMPEG=${FFMPEG_HOST:-$TC/ffmpeg-host}
FFLIBS=
rm -f "$BUILD/h264ref"
if [ -f "$FFMPEG/lib/libavcodec.a" ]; then
    CFLAGS="$CFLAGS -DVV_HAVE_FFMPEG -isystem $FFMPEG/include"
    FFLIBS="$FFMPEG/lib/libavcodec.a $FFMPEG/lib/libavutil.a -lm"
    # shellcheck disable=SC2086
    $CC $CFLAGS -o "$BUILD/h264ref" h264ref.c $FFLIBS -lz -lpthread
else
    echo "no FFmpeg in $FFMPEG: H.264 tests will be skipped"
fi
# shellcheck disable=SC2086
$CC $CFLAGS -o "$BUILD/unit" unit.c ../src/*.c $FFLIBS -lz -lpthread
# shellcheck disable=SC2086
$CC $CFLAGS -o "$BUILD/vvtest" vvtest.c ../src/*.c $FFLIBS -lz -lpthread
"$BUILD/unit"
PYTHONDONTWRITEBYTECODE=1 python3 test_rfb.py "$BUILD"
PYTHONDONTWRITEBYTECODE=1 python3 interop.py "$BUILD"
