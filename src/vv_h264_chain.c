// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Preferred (hardware) decoder with a fallback (software), see vv_h264.h. The choice is made with the first
// data of a stream, which holds its parameter sets. When the preferred one cannot start, the same data goes
// to the fallback; when it fails later, the error goes to the core, which asks for a new stream, and that one
// starts with the fallback.

#include "vv_h264.h"

#include <stdlib.h>

typedef struct chain_dec {
    vv_h264_chain *chain;
    const vv_h264_decoder *api; // NULL until the first data
    void *dec;
    int w, h;
} chain_dec;

static void *chain_create(void *ctx, int w, int h)
{
    vv_h264_chain *chain = ctx;
    if (!chain || !chain->fallback)
        return NULL;
    chain_dec *d = calloc(1, sizeof(*d));
    if (!d)
        return NULL;
    d->chain = chain;
    d->w = w;
    d->h = h;
    return d;
}

static void chain_close(chain_dec *d)
{
    if (d->dec)
        d->api->destroy(d->dec);
    d->dec = NULL;
    d->api = NULL;
}

static int use_fallback(chain_dec *d)
{
    d->api = d->chain->fallback;
    d->dec = d->api->create(d->chain->fallback_ctx, d->w, d->h);
    return d->dec ? 0 : -1;
}

static int chain_decode(void *dec, const uint8_t *data, size_t len)
{
    chain_dec *d = dec;
    vv_h264_chain *chain = d->chain;
    if (!d->dec) {
        if (chain->preferred && !chain->preferred_failed) {
            d->api = chain->preferred;
            d->dec = d->api->create(chain->preferred_ctx, d->w, d->h);
            if (!d->dec)
                chain->preferred_failed = 1;
        }
        if (!d->dec && use_fallback(d))
            return VV_H264_ERROR;
    }
    int rc = d->api->decode(d->dec, data, len);
    if (d->api != chain->preferred || (rc != VV_H264_ERROR && rc != VV_H264_UNAVAILABLE))
        return rc;
    chain->preferred_failed = 1;
    if (rc == VV_H264_ERROR)
        return rc;
    chain_close(d);
    if (use_fallback(d))
        return VV_H264_ERROR;
    return d->api->decode(d->dec, data, len);
}

static int chain_draw(void *dec, uint32_t *dst, int stride, int w, int h)
{
    chain_dec *d = dec;
    if (!d->dec)
        return -1;
    int rc = d->api->draw(d->dec, dst, stride, w, h);
    if (rc && d->api == d->chain->preferred)
        d->chain->preferred_failed = 1;
    return rc;
}

static int chain_hardware(void *dec)
{
    chain_dec *d = dec;
    return d->dec && d->api->hardware && d->api->hardware(d->dec);
}

static void chain_destroy(void *dec)
{
    chain_close(dec);
    free(dec);
}

const vv_h264_decoder vv_h264_chain_decoder = {chain_create, chain_decode, chain_draw, chain_hardware, chain_destroy};
