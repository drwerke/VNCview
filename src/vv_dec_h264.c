// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Encoding 50, "Open H.264" (as TigerVNC and iVNC send it). A rectangle is
//     u32 length, u32 flags (big endian), length bytes of H.264 Annex B
// with flags 1 = reset the decoder of this rectangle, 2 = reset all decoders. One decoder per rectangle
// position and size keeps the reference pictures, so whatever other encodings draw over the same area does
// not disturb the stream. The pictures are decoded without the framebuffer lock and drawn with it.
//
// Errors never close the connection. A broken picture drops its decoder and asks for the whole screen again,
// which makes the server start a new stream. After VV_H264_MAX_ERRORS of them, or if no key frame comes,
// H.264 is withdrawn with a new SetEncodings and the server goes on with the other encodings.

#include "vv_internal.h"

#define FLAG_RESET 1u
#define FLAG_RESET_ALL 2u
#define GOOD_PICTURES 30 // this many in a row forget earlier errors
#define MAX_SKIPPED 90   // rectangles without a decoder and without a key frame

static void drop(vv_client *c, vv_h264_context *x)
{
    if (x->dec)
        c->cb.h264->destroy(x->dec);
    memset(x, 0, sizeof(*x));
}

void vv_h264_reset(vv_client *c)
{
    for (int i = 0; i < VV_H264_CONTEXTS; i++)
        drop(c, &c->h264_ctx[i]);
}

static void set_state(vv_client *c, int state)
{
    pthread_mutex_lock(&c->out_lock);
    c->stats.h264 = state;
    pthread_mutex_unlock(&c->out_lock);
}

int vv_h264_update(vv_client *c)
{
    int on = c->cb.h264 && c->opt.h264_max_pixels > 0 && !c->h264_disabled &&
             (int64_t)c->width * c->height <= c->opt.h264_max_pixels;
    if (on == c->h264_on)
        return 0;
    c->h264_on = on;
    if (on)
        c->h264_offered = 1;
    else
        vv_h264_reset(c);
    set_state(c, on ? VV_H264_OFFERED : VV_H264_OFF);
    return 1;
}

static void disable(vv_client *c)
{
    c->h264_disabled = 1;
    if (vv_h264_update(c))
        c->h264_renegotiate = 1;
    c->h264_refresh = 1;
}

static void failure(vv_client *c)
{
    c->h264_good = 0;
    c->h264_skipped = 1; // the rest of this stream is skipped without asking again
    if (++c->h264_errors >= VV_H264_MAX_ERRORS)
        disable(c);
    else
        c->h264_refresh = 1;
}

// Whether the Annex B data holds a sequence parameter set, so that a new decoder can start with it.
static int has_parameters(const uint8_t *p, size_t len)
{
    for (size_t i = 0; i + 3 < len; i++)
        if (!p[i] && !p[i + 1] && p[i + 2] == 1 && (p[i + 3] & 0x1f) == 7)
            return 1;
    return 0;
}

static vv_h264_context *find(vv_client *c, int x, int y, int w, int h)
{
    for (int i = 0; i < VV_H264_CONTEXTS; i++) {
        vv_h264_context *k = &c->h264_ctx[i];
        if (k->dec && k->x == x && k->y == y && k->w == w && k->h == h)
            return k;
    }
    return NULL;
}

// A free slot, or the one not used for the longest time.
static vv_h264_context *slot(vv_client *c)
{
    vv_h264_context *old = &c->h264_ctx[0];
    for (int i = 0; i < VV_H264_CONTEXTS; i++) {
        vv_h264_context *k = &c->h264_ctx[i];
        if (!k->dec)
            return k;
        if (k->used < old->used)
            old = k;
    }
    drop(c, old);
    return old;
}

static void count(vv_client *c, vv_h264_context *k, uint64_t us)
{
    int hw = c->cb.h264->hardware && c->cb.h264->hardware(k->dec);
    float ms = (float)us / 1000;
    pthread_mutex_lock(&c->out_lock);
    c->stats.h264 = hw ? VV_H264_HARDWARE : VV_H264_SOFTWARE;
    c->stats.h264_ms = c->stats.h264_frames ? c->stats.h264_ms + (ms - c->stats.h264_ms) / 8 : ms;
    c->stats.h264_frames++;
    pthread_mutex_unlock(&c->out_lock);
}

// Returns 1 if the rectangle was drawn, 0 if not, -1 if the connection is lost.
int vv_dec_h264(vv_client *c, int x, int y, int w, int h)
{
    const uint8_t *p = vv_get(c, 8);
    if (!p)
        return -1;
    uint32_t len = vv_be32(p), flags = vv_be32(p + 4);
    if (len > VV_H264_MAX_BYTES)
        return vv_fail(c, VV_ERR_PROTOCOL, "H.264 data too long (%u bytes)", len);
    uint8_t *data = vv_scratch(c, (size_t)len + VV_H264_PADDING);
    if (!data || vv_read(c, data, len))
        return -1;
    memset(data + len, 0, VV_H264_PADDING);

    if (flags & FLAG_RESET_ALL) {
        vv_h264_reset(c);
    } else if (flags & FLAG_RESET) {
        vv_h264_context *k = find(c, x, y, w, h);
        if (k)
            drop(c, k);
    }
    // Sent before the server learnt that we no longer take H.264: consumed and ignored.
    if (!c->h264_on || !len || !w || !h)
        return 0;

    vv_h264_context *k = find(c, x, y, w, h);
    if (!k) {
        if (!has_parameters(data, len)) { // a stream we dropped: wait for its next key frame
            if (!c->h264_skipped++)
                c->h264_refresh = 1;
            else if (c->h264_skipped > MAX_SKIPPED)
                disable(c);
            return 0;
        }
        k = slot(c);
        k->dec = c->cb.h264->create(c->cb.h264_ctx, w, h);
        if (!k->dec) {
            failure(c);
            return 0;
        }
        k->x = x;
        k->y = y;
        k->w = w;
        k->h = h;
        c->h264_skipped = 0;
    }
    k->used = ++c->h264_clock;

    uint64_t start = vv_now_us();
    int rc = c->cb.h264->decode(k->dec, data, len);
    if (rc == VV_H264_NO_PICTURE)
        return 0;
    if (rc == VV_H264_PICTURE) {
        vv_client_lock(c);
        rc = c->cb.h264->draw(k->dec, c->fb + (size_t)y * c->width + x, c->width, w, h);
        vv_client_unlock(c);
    }
    if (rc) {
        drop(c, k);
        failure(c);
        return 0;
    }
    count(c, k, vv_now_us() - start);
    if (c->h264_errors && ++c->h264_good >= GOOD_PICTURES)
        c->h264_errors = c->h264_good = 0;
    return 1;
}
