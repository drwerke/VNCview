// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// The H.264 decoders that can be given to the core (vv_callbacks.h264, see vv_rfb.h).
#ifndef VV_H264_H
#define VV_H264_H

#include "vv_rfb.h"

// Software decoder (FFmpeg's libavcodec, LGPL). NULL if the core was built without it.
// Its context is not used: any h264_ctx does.
const vv_h264_decoder *vv_h264_software(void);
// Hardware decoder (private VideoToolbox of iOS, loaded at run time). NULL where there is none.
// Its context is not used. decode() answers VV_H264_UNAVAILABLE if no session can be had.
const vv_h264_decoder *vv_h264_hardware(void);

// The first decoder that works: hardware while it can, then software for as long as the chain lives.
// One chain per connection; h264 = &vv_h264_chain_decoder, h264_ctx = the chain.
typedef struct vv_h264_chain {
    const vv_h264_decoder *preferred; // may be NULL
    const vv_h264_decoder *fallback;
    void *preferred_ctx, *fallback_ctx;
    int preferred_failed; // network thread only
} vv_h264_chain;

extern const vv_h264_decoder vv_h264_chain_decoder;

#endif
