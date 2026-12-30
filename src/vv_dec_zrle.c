// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// ZRLE: 64x64 tiles in one zlib stream. CPIXEL is 3 bytes B,G,R for our pixel format. Each tile is
// decoded into a small buffer, then copied under the framebuffer lock.

#include "vv_internal.h"

#define TILE 64

static inline uint32_t cpixel(const uint8_t *p) { return (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }

static int run_length(vv_client *c, vv_zr *zr, int max, int *len)
{
    int n = 1;
    for (;;) {
        const uint8_t *p = vv_zr_get(c, zr, 1);
        if (!p)
            return -1;
        n += *p;
        if (n > max)
            return vv_fail(c, VV_ERR_PROTOCOL, "ZRLE run longer than its tile");
        if (*p != 255)
            break;
    }
    *len = n;
    return 0;
}

static int decode_tile(vv_client *c, vv_zr *zr, uint32_t *tile, int w, int h)
{
    const uint8_t *p = vv_zr_get(c, zr, 1);
    if (!p)
        return -1;
    unsigned sub = *p;
    int count = w * h;
    uint32_t palette[128];

    if (sub == 0) { // raw
        if (!(p = vv_zr_get(c, zr, (size_t)count * 3)))
            return -1;
        for (int i = 0; i < count; i++)
            tile[i] = cpixel(p + 3 * i);
        return 0;
    }
    if ((sub > 16 && sub < 128) || sub == 129)
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad ZRLE subencoding %u", sub);

    int colours = sub & 127;
    if (colours) {
        if (!(p = vv_zr_get(c, zr, (size_t)colours * 3)))
            return -1;
        for (int i = 0; i < colours; i++)
            palette[i] = cpixel(p + 3 * i);
    }

    if (sub == 1) { // solid
        for (int i = 0; i < count; i++)
            tile[i] = palette[0];
    } else if (sub <= 16 && sub) { // packed palette
        int bits = colours == 2 ? 1 : colours <= 4 ? 2 : 4;
        size_t rowlen = ((size_t)w * bits + 7) / 8;
        unsigned mask = (1u << bits) - 1;
        for (int j = 0; j < h; j++) {
            if (!(p = vv_zr_get(c, zr, rowlen)))
                return -1;
            for (int i = 0; i < w; i++) {
                unsigned idx = (p[i * bits / 8] >> (8 - bits - (i * bits & 7))) & mask;
                if (idx >= (unsigned)colours)
                    return vv_fail(c, VV_ERR_PROTOCOL, "ZRLE palette index out of range");
                tile[j * w + i] = palette[idx];
            }
        }
    } else { // plain (128) or palette RLE
        int at = 0;
        while (at < count) {
            uint32_t colour;
            int len = 1;
            if (sub == 128) {
                if (!(p = vv_zr_get(c, zr, 3)))
                    return -1;
                colour = cpixel(p);
                if (run_length(c, zr, count - at, &len))
                    return -1;
            } else {
                if (!(p = vv_zr_get(c, zr, 1)))
                    return -1;
                int idx = *p & 127, run = *p & 128;
                if (idx >= colours)
                    return vv_fail(c, VV_ERR_PROTOCOL, "ZRLE palette index out of range");
                colour = palette[idx];
                if (run && run_length(c, zr, count - at, &len))
                    return -1;
            }
            while (len--)
                tile[at++] = colour;
        }
    }
    return 0;
}

int vv_dec_zrle(vv_client *c, int x, int y, int w, int h)
{
    uint32_t len;
    if (vv_read_u32(c, &len))
        return -1;
    // Worst case: every pixel a run of one in plain RLE (4 bytes), plus tile headers and palettes.
    if (len > vv_zbound((uint64_t)w * h * 5 + 1024))
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad ZRLE length %u", len);
    vv_zr zr;
    if (vv_zr_open(c, &zr, &c->zrle_stream, len))
        return -1;
    uint32_t tile[TILE * TILE];
    for (int ty = 0; ty < h; ty += TILE) {
        int th = h - ty < TILE ? h - ty : TILE;
        for (int tx = 0; tx < w; tx += TILE) {
            int tw = w - tx < TILE ? w - tx : TILE;
            if (decode_tile(c, &zr, tile, tw, th))
                return -1;
            vv_client_lock(c);
            uint32_t *dst = c->fb + (size_t)(y + ty) * c->width + x + tx;
            for (int j = 0; j < th; j++, dst += c->width)
                memcpy(dst, tile + j * tw, (size_t)tw * 4);
            vv_client_unlock(c);
        }
    }
    return vv_zr_finish(c, &zr);
}
