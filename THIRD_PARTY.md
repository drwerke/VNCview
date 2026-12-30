<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# Third-party software in VNCview

VNCview is GPL-3.0-or-later. Besides the iOS frameworks and the system's zlib, the app contains one library, linked
statically.

## FFmpeg 7.1.6 (libavcodec, libavutil)

The software H.264 decoder. Copyright (c) the FFmpeg developers, <https://ffmpeg.org/>.

Licence: GNU Lesser General Public License, version 2.1 or later (text in `COPYING.LGPLv2.1`, shipped in the app
bundle and in `third_party/` of the source). No GPL, version-3-only or nonfree part of FFmpeg is enabled.

Source: the official release archive <https://ffmpeg.org/releases/ffmpeg-7.1.6.tar.xz>, SHA-256
`d1406dea139dba8b99409d78222272fe25fe30cc5dad7e11c70874f45e4ed17f`.

Build: `tools/build_ffmpeg.sh` in the VNCview source (<https://github.com/drwerke/VNCview>). It configures with

    --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network --disable-avdevice
    --disable-avformat --disable-avfilter --disable-swscale --disable-swresample --disable-postproc --disable-pthreads
    --disable-debug --disable-error-resilience --disable-pixelutils --enable-decoder=h264

plus the target options (armv7/armv7s with NEON, ARM mode, position independent). One change to the FFmpeg source,
made by the script: H.264 with more than 8 bits per sample is refused and the code for it is not compiled.

To use a modified FFmpeg: build it with the script (or your own way) and run `make ipa FFMPEG=/path/to/ffmpeg`, which
takes the libraries from `/path/to/ffmpeg-armv7` and `/path/to/ffmpeg-armv7s`. VNCview's own source is all published,
so the app can be relinked with it.

## Patents

H.264 is covered by patents in some countries. This software comes with no patent licence.
