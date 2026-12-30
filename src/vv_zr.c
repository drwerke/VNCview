// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Streaming inflate over the connection: bounded buffers, decoders get pointers into the output.

#include "vv_internal.h"

int vv_zr_open(vv_client *c, vv_zr *zr, vv_zstream *s, size_t comp_len)
{
    if (!s->ready) {
        memset(&s->z, 0, sizeof(s->z));
        if (inflateInit(&s->z) != Z_OK)
            return vv_fail(c, VV_ERR_MEMORY, "Out of memory (zlib)");
        s->ready = 1;
    }
    s->z.avail_in = 0;
    zr->z = &s->z;
    zr->comp_left = comp_len;
    zr->out.p = c->zout;
    zr->out.r = zr->out.w = 0;
    return 0;
}

// One step: refill the input if needed, then inflate into the free space of the output buffer.
// Returns the number of bytes produced, or -1.
static long zr_step(vv_client *c, vv_zr *zr)
{
    z_stream *z = zr->z;
    if (!z->avail_in && zr->comp_left) {
        size_t n = zr->comp_left < VV_BUF_SIZE ? zr->comp_left : VV_BUF_SIZE;
        // Take what has already arrived, at least one byte.
        if (vv_need(c, 1))
            return -1;
        if (n > c->in.w - c->in.r)
            n = c->in.w - c->in.r;
        memcpy(c->cbuf, c->in.p + c->in.r, n);
        c->in.r += n;
        zr->comp_left -= n;
        z->next_in = c->cbuf;
        z->avail_in = (uInt)n;
    }
    size_t room = VV_BUF_SIZE - zr->out.w;
    uInt had_in = z->avail_in;
    z->next_out = zr->out.p + zr->out.w;
    z->avail_out = (uInt)room;
    int rc = inflate(z, Z_SYNC_FLUSH);
    size_t got = room - z->avail_out;
    zr->out.w += got;
    if (rc != Z_OK && rc != Z_BUF_ERROR && !(rc == Z_STREAM_END && !z->avail_in && !zr->comp_left))
        return vv_fail(c, VV_ERR_PROTOCOL, "Corrupt compressed data");
    if (!got && had_in && z->avail_in == had_in)
        return vv_fail(c, VV_ERR_PROTOCOL, "Corrupt compressed data");
    return (long)got;
}

int vv_zr_need(vv_client *c, vv_zr *zr, size_t n)
{
    vv_buf *b = &zr->out;
    if (!zr->z)
        return vv_fail(c, VV_ERR_PROTOCOL, "Short rectangle data");
    if (b->r) {
        memmove(b->p, b->p + b->r, b->w - b->r);
        b->w -= b->r;
        b->r = 0;
    }
    while (b->w < n) {
        long got = zr_step(c, zr);
        if (got < 0)
            return -1;
        if (!got && !zr->z->avail_in && !zr->comp_left)
            return vv_fail(c, VV_ERR_PROTOCOL, "Truncated compressed data");
    }
    return 0;
}

int vv_zr_finish(vv_client *c, vv_zr *zr)
{
    if (zr->out.w != zr->out.r)
        return vv_fail(c, VV_ERR_PROTOCOL, "Too much data in rectangle");
    if (!zr->z)
        return 0;
    for (;;) {
        zr->out.r = zr->out.w = 0;
        long got = zr_step(c, zr);
        if (got < 0)
            return -1;
        if (got)
            return vv_fail(c, VV_ERR_PROTOCOL, "Too much data in rectangle");
        if (!zr->z->avail_in && !zr->comp_left)
            return 0;
    }
}
