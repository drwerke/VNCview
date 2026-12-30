// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Tight: fill, JPEG, and basic compression with the copy, palette and gradient filters.
// TPIXEL is 3 bytes R,G,B for our pixel format.

#include "vv_internal.h"

#define TIGHT_MAX_WIDTH 2048
#define TIGHT_MIN_COMPRESS 12

static inline uint32_t tpixel(const uint8_t *p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }

static int compact_length(vv_client *c, uint32_t *len)
{
    uint32_t v = 0;
    for (int i = 0; i < 3; i++) {
        const uint8_t *p = vv_get(c, 1);
        if (!p)
            return -1;
        v |= (uint32_t)(i < 2 ? *p & 0x7f : *p) << (7 * i);
        if (i == 2 || !(*p & 0x80))
            break;
    }
    *len = v;
    return 0;
}

static int jpeg_rect(vv_client *c, int x, int y, int w, int h)
{
    uint32_t len;
    if (compact_length(c, &len))
        return -1;
    if (!c->cb.decode_jpeg)
        return vv_fail(c, VV_ERR_PROTOCOL, "Unexpected JPEG rectangle");
    if (!len || !w || !h || len > (uint64_t)w * h * 4 + 65536)
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad JPEG rectangle");
    uint8_t *data = vv_scratch(c, len);
    if (!data || vv_read(c, data, len))
        return -1;
    vv_client_lock(c);
    int rc = c->cb.decode_jpeg(c->cb.ctx, data, len, c->fb + (size_t)y * c->width + x, c->width, w, h);
    vv_client_unlock(c);
    return rc ? vv_fail(c, VV_ERR_PROTOCOL, "Invalid JPEG data") : 0;
}

// Undoes the gradient filter for one row; the previous row is read back from the framebuffer.
static void gradient_row(uint32_t *dst, const uint32_t *up, const uint8_t *src, int w)
{
    int left[3] = {0, 0, 0}, upleft[3] = {0, 0, 0};
    for (int i = 0; i < w; i++, src += 3) {
        uint32_t above = up ? up[i] : 0, pix = 0;
        for (int k = 0; k < 3; k++) {
            int shift = 16 - 8 * k;
            int u = (int)(above >> shift) & 255;
            int pred = left[k] + u - upleft[k];
            pred = pred < 0 ? 0 : pred > 255 ? 255 : pred;
            left[k] = (pred + src[k]) & 255;
            upleft[k] = u;
            pix |= (uint32_t)left[k] << shift;
        }
        dst[i] = pix;
    }
}

enum { FILTER_COPY = 0, FILTER_PALETTE = 1, FILTER_GRADIENT = 2 };

int vv_dec_tight(vv_client *c, int x, int y, int w, int h)
{
    const uint8_t *p = vv_get(c, 1);
    if (!p)
        return -1;
    unsigned ctl = *p;
    for (int i = 0; i < 4; i++)
        if ((ctl & (1u << i)) && c->tight_stream[i].ready && inflateReset(&c->tight_stream[i].z) != Z_OK)
            return vv_fail(c, VV_ERR_PROTOCOL, "zlib reset failed");
    unsigned type = ctl >> 4;

    if (type == 8) { // fill
        if (!(p = vv_get(c, 3)))
            return -1;
        uint32_t colour = tpixel(p);
        vv_client_lock(c);
        vv_fill(c, x, y, w, h, colour);
        vv_client_unlock(c);
        return 0;
    }
    if (type == 9)
        return jpeg_rect(c, x, y, w, h);
    if (type > 9)
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad Tight compression type %u", type);
    if (w > TIGHT_MAX_WIDTH)
        return vv_fail(c, VV_ERR_PROTOCOL, "Tight rectangle too wide");

    unsigned filter = FILTER_COPY;
    if (type & 4) {
        if (!(p = vv_get(c, 1)))
            return -1;
        filter = *p;
    }
    uint32_t palette[256];
    int colours = 0;
    size_t rowlen = (size_t)w * 3;
    if (filter == FILTER_PALETTE) {
        if (!(p = vv_get(c, 1)))
            return -1;
        colours = *p + 1;
        if (colours < 2)
            return vv_fail(c, VV_ERR_PROTOCOL, "Bad Tight palette size");
        if (!(p = vv_get(c, (size_t)colours * 3)))
            return -1;
        for (int i = 0; i < colours; i++)
            palette[i] = tpixel(p + 3 * i);
        rowlen = colours == 2 ? ((size_t)w + 7) / 8 : (size_t)w;
    } else if (filter != FILTER_COPY && filter != FILTER_GRADIENT) {
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad Tight filter %u", filter);
    }

    size_t total = rowlen * (size_t)h;
    vv_zr zr;
    if (total < TIGHT_MIN_COMPRESS) { // sent as is, without a length
        zr.z = NULL;
        zr.comp_left = 0;
        zr.out.p = c->zout;
        zr.out.r = 0;
        zr.out.w = total;
        if (vv_read(c, c->zout, total))
            return -1;
    } else {
        uint32_t len;
        if (compact_length(c, &len))
            return -1;
        if (len > vv_zbound(total))
            return vv_fail(c, VV_ERR_PROTOCOL, "Bad Tight length %u", len);
        if (vv_zr_open(c, &zr, &c->tight_stream[type & 3], len))
            return -1;
    }

    for (int row = 0; rowlen && row < h;) {
        if (zr.out.w - zr.out.r < rowlen && vv_zr_need(c, &zr, rowlen))
            return -1;
        size_t avail = (zr.out.w - zr.out.r) / rowlen;
        int n = avail < (size_t)(h - row) ? (int)avail : h - row;
        uint32_t *dst = c->fb + (size_t)(y + row) * c->width + x;
        int bad = 0;
        vv_client_lock(c);
        for (int j = 0; j < n && !bad; j++, row++, dst += c->width, zr.out.r += rowlen) {
            const uint8_t *src = zr.out.p + zr.out.r;
            if (filter == FILTER_COPY) {
                for (int i = 0; i < w; i++)
                    dst[i] = tpixel(src + 3 * i);
            } else if (filter == FILTER_GRADIENT) {
                gradient_row(dst, row ? dst - c->width : NULL, src, w);
            } else if (colours == 2) {
                for (int i = 0; i < w; i++)
                    dst[i] = palette[(src[i >> 3] >> (7 - (i & 7))) & 1];
            } else {
                for (int i = 0; i < w; i++) {
                    if (src[i] >= colours) {
                        bad = 1;
                        break;
                    }
                    dst[i] = palette[src[i]];
                }
            }
        }
        vv_client_unlock(c);
        if (bad)
            return vv_fail(c, VV_ERR_PROTOCOL, "Tight palette index out of range");
    }
    return vv_zr_finish(c, &zr);
}
