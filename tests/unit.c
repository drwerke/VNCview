// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Unit tests: DES, VNC Authentication response, keysyms.

#include <stdio.h>
#include <string.h>

#include "vv_des.h"
#include "vv_rfb.h"
#include "vv_yuv.h"

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

// Odd sizes, nothing written outside the rectangle.
static void yuv(void)
{
    enum { W = 37, H = 5, STRIDE = 40 };
    uint8_t y[H * W], u[3 * 19], v[3 * 19];
    for (int i = 0; i < H * W; i++)
        y[i] = (uint8_t)(i * 7);
    for (int i = 0; i < 3 * 19; i++) {
        u[i] = (uint8_t)(i * 5 + 3);
        v[i] = (uint8_t)(255 - i * 3);
    }
    for (int full = 0; full < 2; full++) {
        const vv_yuv_matrix *m = vv_yuv_matrix_for(full, 0);
        uint32_t a[(H + 1) * STRIDE];
        memset(a, 0xee, sizeof(a));
        vv_i420_to_bgrx(y, W, u, 19, v, 19, a, STRIDE, W, H, m);
        for (int j = 0; j <= H; j++)
            for (int i = 0; i < STRIDE; i++)
                CHECK((a[j * STRIDE + i] == 0xeeeeeeee) == (j == H || i >= W));
    }
    // black and white of the video range
    const uint8_t black[4] = {16, 16, 16, 16}, white[4] = {235, 235, 235, 235}, grey = 128;
    uint32_t out[4];
    vv_i420_to_bgrx(black, 2, &grey, 1, &grey, 1, out, 2, 2, 2, vv_yuv_matrix_for(0, 0));
    CHECK(out[0] == 0 && out[3] == 0);
    vv_i420_to_bgrx(white, 2, &grey, 1, &grey, 1, out, 2, 2, 2, vv_yuv_matrix_for(0, 0));
    CHECK(out[0] >= 0xfcfcfc && out[0] == out[3]);
}

static void des(const char *key, const char *plain, const char *cipher)
{
    uint8_t out[8];
    vv_des_encrypt((const uint8_t *)key, (const uint8_t *)plain, out);
    CHECK(memcmp(out, cipher, 8) == 0);
}

int main(void)
{
    des("\x13\x34\x57\x79\x9B\xBC\xDF\xF1", "\x01\x23\x45\x67\x89\xAB\xCD\xEF", "\x85\xE8\x13\x54\x0F\x0A\xB4\x05");
    des("\x01\x23\x45\x67\x89\xAB\xCD\xEF", "Now is t", "\x3F\xA4\x0E\x8A\x98\x4D\x48\x15");
    des("\x0E\x32\x92\x32\xEA\x6D\x0D\x73", "\x87\x87\x87\x87\x87\x87\x87\x87", "\0\0\0\0\0\0\0\0");
    des("\x01\x01\x01\x01\x01\x01\x01\x01", "\0\0\0\0\0\0\0\0", "\x8C\xA6\x4D\xE9\xC1\xB1\x23\xA7");

    // Expected value: openssl enc -des-ecb with the bit-reversed password as key.
    static const uint8_t expected[16] = {0xb8, 0x66, 0x92, 0x41, 0x25, 0xc8, 0xee, 0xbb,
                                         0x9d, 0xeb, 0xc1, 0xdb, 0x61, 0xc5, 0x38, 0xe2};
    uint8_t challenge[16], response[16], other[16];
    for (int i = 0; i < 16; i++)
        challenge[i] = (uint8_t)i;
    vv_des_vnc_response("password", challenge, response);
    CHECK(memcmp(response, expected, 16) == 0);
    vv_des_vnc_response("password-longer", challenge, other); // only 8 characters count
    CHECK(memcmp(other, expected, 16) == 0);
    vv_des_vnc_response("passwor", challenge, other);
    CHECK(memcmp(other, expected, 16) != 0);

    CHECK(vv_keysym_from_unicode('a') == 'a');
    CHECK(vv_keysym_from_unicode(' ') == ' ');
    CHECK(vv_keysym_from_unicode(0xe8) == 0xe8);
    CHECK(vv_keysym_from_unicode('\n') == VV_XK_Return);
    CHECK(vv_keysym_from_unicode('\b') == VV_XK_BackSpace);
    CHECK(vv_keysym_from_unicode('\t') == VV_XK_Tab);
    CHECK(vv_keysym_from_unicode(0x20ac) == 0x010020ac);
    CHECK(vv_keysym_from_unicode(0x100) == 0x01000100);
    CHECK(vv_keysym_from_unicode(0) == 0);
    CHECK(vv_keysym_from_unicode(0x7f) == 0);
    CHECK(vv_keysym_from_unicode(0x85) == 0);
    CHECK(vv_keysym_from_unicode(0xd800) == 0);
    CHECK(vv_keysym_from_unicode(0x1f600) == 0);

    vv_options o;
    vv_options_default(&o);
    CHECK(o.shared == 1 && o.view_only == 0 && o.jpeg_quality == 6 && o.compress_level == 6);
    CHECK(o.h264_max_pixels == 0);
    yuv();

    printf("unit: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
