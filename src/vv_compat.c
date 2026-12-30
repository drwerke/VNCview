// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// iOS 6 has memset_pattern16 in libSystem, but the iPhoneOS 9.3 SDK stubs do not list it, and clang turns
// loops of FFmpeg's h264 decoder into calls to it (same fix as legacygram's TGLCompat.m).
#include <stddef.h>

typedef int vv_compat_not_empty;

#ifdef __APPLE__
__attribute__((noinline, optnone)) void memset_pattern16(void *b, const void *pattern16, size_t len)
{
    unsigned char *d = b;
    const unsigned char *p = pattern16;
    for (size_t i = 0; i < len; i++)
        d[i] = p[i & 15];
}
#endif
