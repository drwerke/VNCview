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

// Why the hardware decoder was last given up in this process: 0 never, an OSStatus of VideoToolbox or
// CoreMedia (negative, such as -12913 inside the app sandbox), or one of these. Any thread; for display only.
enum {
    VV_H264_HW_NOT_LOADED = 1, // no VideoToolbox, or not on iOS
    VV_H264_HW_FORMAT = 2,     // no format description or session without an error code
    VV_H264_HW_PARAMETERS = 3, // SPS or PPS too large for it
    VV_H264_HW_NO_PICTURE = 4, // a frame decoded without error gave no picture
    VV_H264_HW_PICTURE = 5     // its picture was not BGRA, or of a size that does not fit the rectangle
};
int vv_h264_hardware_error(void);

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
