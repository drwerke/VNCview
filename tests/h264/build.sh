#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# Builds the armv7s benchmarks into build/ (ignored output, safe to delete). TC and IVNC can be overridden.
set -eu
cd "$(dirname "$0")"
TC=$(cd "${TC:-../../../legacygram/toolchain}" && pwd)
IVNC=${IVNC:-../../../ivnc}
B=$TC/linux/iphone/bin
CC="$B/clang -target armv7s-apple-ios6.0 -arch armv7s -isysroot $TC/iPhoneOS9.3.sdk -miphoneos-version-min=6.0 -std=gnu99 -O2 \
 -mllvm -enable-aa-sched-mi=false -mllvm -post-RA-scheduler=false -Wl,-dead_strip -fuse-ld=$B/ld"
mkdir -p build
$CC -o build/vtprobe vtprobe.c
$CC -o build/mkstream -I"$IVNC/src" mkstream.c "$IVNC/src/annexb.c" -lz -framework CoreFoundation -framework CoreGraphics \
    -framework CoreMedia -framework CoreVideo -framework ImageIO -framework IOKit
$CC -o build/vtdecode vtdecode.c -framework CoreFoundation -framework CoreMedia -framework CoreVideo -framework IOKit
$CC -o build/swdecode -isystem "$TC/ffmpeg-armv7s/include" swdecode.c compat.c "$TC/ffmpeg-armv7s/lib/libavcodec.a" \
    "$TC/ffmpeg-armv7s/lib/libavutil.a" -lm -lz -framework CoreFoundation -framework IOKit
for p in vtprobe mkstream vtdecode swdecode; do $B/ldid -S build/$p; done
