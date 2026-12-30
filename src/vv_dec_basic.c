// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Raw, CopyRect, RRE, Hextile and Zlib. Network reads happen without the framebuffer lock; pixels
// are written with it, a batch at a time.

#include "vv_internal.h"

static void copy_pixels(uint32_t *dst, const uint8_t *src, int n)
{
    for (int i = 0; i < n; i++)
        dst[i] = vv_pixel(src + 4 * i);
}

// Writes rows of w 32-bit pixels taken from b, as many as it holds, up to h. Returns rows written.
static int put_rows(vv_client *c, vv_buf *b, int x, int y, int w, int h)
{
    size_t stride = (size_t)w * 4;
    size_t avail = (b->w - b->r) / stride;
    int n = avail < (size_t)h ? (int)avail : h;
    uint32_t *dst = c->fb + (size_t)y * c->width + x;
    vv_client_lock(c);
    for (int j = 0; j < n; j++, dst += c->width, b->r += stride)
        copy_pixels(dst, b->p + b->r, w);
    vv_client_unlock(c);
    return n;
}

int vv_dec_raw(vv_client *c, int x, int y, int w, int h)
{
    if (!w)
        return 0;
    for (int done = 0; done < h;) {
        if (vv_need(c, (size_t)w * 4))
            return -1;
        done += put_rows(c, &c->in, x, y + done, w, h - done);
    }
    return 0;
}

int vv_dec_zlib(vv_client *c, int x, int y, int w, int h)
{
    uint32_t len;
    if (vv_read_u32(c, &len))
        return -1;
    if (len > vv_zbound((uint64_t)w * h * 4))
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad Zlib length %u", len);
    vv_zr zr;
    if (vv_zr_open(c, &zr, &c->zlib_stream, len))
        return -1;
    for (int done = 0; w && done < h;) {
        if (vv_zr_need(c, &zr, (size_t)w * 4))
            return -1;
        done += put_rows(c, &zr.out, x, y + done, w, h - done);
    }
    return vv_zr_finish(c, &zr);
}

int vv_dec_copyrect(vv_client *c, int x, int y, int w, int h)
{
    const uint8_t *p = vv_get(c, 4);
    if (!p)
        return -1;
    int sx = (int)vv_be16(p), sy = (int)vv_be16(p + 2);
    if (sx + w > c->width || sy + h > c->height)
        return vv_fail(c, VV_ERR_PROTOCOL, "CopyRect source outside the screen");
    vv_client_lock(c);
    int down = sy < y; // overlapping: start from the far end
    for (int j = 0; j < h; j++) {
        int row = down ? h - 1 - j : j;
        memmove(c->fb + (size_t)(y + row) * c->width + x, c->fb + (size_t)(sy + row) * c->width + sx,
                (size_t)w * 4);
    }
    vv_client_unlock(c);
    return 0;
}

int vv_dec_rre(vv_client *c, int x, int y, int w, int h)
{
    const uint8_t *p = vv_get(c, 8);
    if (!p)
        return -1;
    uint32_t count = vv_be32(p), bg = vv_pixel(p + 4);
    if (count > (uint32_t)w * (uint32_t)h)
        return vv_fail(c, VV_ERR_PROTOCOL, "Bad RRE subrectangle count");
    vv_client_lock(c);
    vv_fill(c, x, y, w, h, bg);
    vv_client_unlock(c);
    while (count) {
        if (vv_need(c, 12))
            return -1;
        size_t n = (c->in.w - c->in.r) / 12;
        if (n > count)
            n = count;
        if (n > 1024)
            n = 1024;
        const uint8_t *s = vv_get(c, n * 12);
        int bad = 0;
        vv_client_lock(c);
        for (size_t i = 0; i < n && !bad; i++, s += 12) {
            int rx = (int)vv_be16(s + 4), ry = (int)vv_be16(s + 6);
            int rw = (int)vv_be16(s + 8), rh = (int)vv_be16(s + 10);
            if (rx + rw > w || ry + rh > h)
                bad = 1;
            else
                vv_fill(c, x + rx, y + ry, rw, rh, vv_pixel(s));
        }
        vv_client_unlock(c);
        if (bad)
            return vv_fail(c, VV_ERR_PROTOCOL, "RRE subrectangle outside its rectangle");
        count -= (uint32_t)n;
    }
    return 0;
}

enum { HT_RAW = 1, HT_BG = 2, HT_FG = 4, HT_SUBRECTS = 8, HT_COLOURED = 16 };

int vv_dec_hextile(vv_client *c, int x, int y, int w, int h)
{
    uint32_t bg = 0, fg = 0;
    for (int ty = 0; ty < h; ty += 16) {
        int th = h - ty < 16 ? h - ty : 16;
        for (int tx = 0; tx < w; tx += 16) {
            int tw = w - tx < 16 ? w - tx : 16;
            const uint8_t *p = vv_get(c, 1);
            if (!p)
                return -1;
            unsigned sub = *p;
            if (sub & HT_RAW) {
                p = vv_get(c, (size_t)tw * th * 4);
                if (!p)
                    return -1;
                vv_client_lock(c);
                for (int j = 0; j < th; j++)
                    copy_pixels(c->fb + (size_t)(y + ty + j) * c->width + x + tx, p + (size_t)j * tw * 4, tw);
                vv_client_unlock(c);
                continue;
            }
            if (sub & HT_BG) {
                if (!(p = vv_get(c, 4)))
                    return -1;
                bg = vv_pixel(p);
            }
            if (sub & HT_FG) {
                if (!(p = vv_get(c, 4)))
                    return -1;
                fg = vv_pixel(p);
            }
            unsigned count = 0;
            size_t each = (sub & HT_COLOURED) ? 6 : 2;
            if (sub & HT_SUBRECTS) {
                if (!(p = vv_get(c, 1)))
                    return -1;
                count = *p;
            }
            p = vv_get(c, count * each);
            if (!p)
                return -1;
            int bad = 0;
            vv_client_lock(c);
            vv_fill(c, x + tx, y + ty, tw, th, bg);
            for (unsigned i = 0; i < count && !bad; i++) {
                uint32_t colour = fg;
                if (sub & HT_COLOURED) {
                    colour = vv_pixel(p);
                    p += 4;
                }
                int sx = p[0] >> 4, sy = p[0] & 15, sw = (p[1] >> 4) + 1, sh = (p[1] & 15) + 1;
                p += 2;
                if (sx + sw > tw || sy + sh > th)
                    bad = 1;
                else
                    vv_fill(c, x + tx + sx, y + ty + sy, sw, sh, colour);
            }
            vv_client_unlock(c);
            if (bad)
                return vv_fail(c, VV_ERR_PROTOCOL, "Hextile subrectangle outside its tile");
        }
    }
    return 0;
}
