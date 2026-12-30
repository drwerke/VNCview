// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Software H.264 decoder: FFmpeg's libavcodec (LGPL-2.1-or-later, see THIRD_PARTY.md), one thread, pictures
// delivered at once. Built only with VV_HAVE_FFMPEG.

#include "vv_h264.h"

#ifndef VV_HAVE_FFMPEG

const vv_h264_decoder *vv_h264_software(void) { return NULL; }

#else

#include "vv_yuv.h"

#include <libavcodec/avcodec.h>
#include <libavutil/log.h>
#include <stdlib.h>

typedef struct ff_dec {
    AVCodecContext *ctx;
    AVPacket *packet;
    AVFrame *frame;
} ff_dec;

static void ff_destroy(void *dec)
{
    ff_dec *d = dec;
    avcodec_free_context(&d->ctx);
    av_packet_free(&d->packet);
    av_frame_free(&d->frame);
    free(d);
}

static void *ff_create(void *unused, int w, int h)
{
    (void)unused;
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    ff_dec *d = calloc(1, sizeof(*d));
    if (!codec || !d) {
        free(d);
        return NULL;
    }
    av_log_set_level(AV_LOG_QUIET); // its messages describe what the server sent
    d->ctx = avcodec_alloc_context3(codec);
    d->packet = av_packet_alloc();
    d->frame = av_frame_alloc();
    if (d->ctx) {
        d->ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
        d->ctx->thread_count = 1;
        d->ctx->err_recognition |= AV_EF_EXPLODE;
        // The stream may not ask for more memory than the rectangle needs (macroblocks and some room).
        d->ctx->max_pixels = (int64_t)(w + 64) * (h + 64);
    }
    if (!d->ctx || !d->packet || !d->frame || avcodec_open2(d->ctx, codec, NULL) < 0) {
        ff_destroy(d);
        return NULL;
    }
    return d;
}

static int ff_decode(void *dec, const uint8_t *data, size_t len)
{
    ff_dec *d = dec;
    d->packet->data = (uint8_t *)data; // not reference counted: the decoder copies it
    d->packet->size = (int)len;
    if (avcodec_send_packet(d->ctx, d->packet) < 0)
        return VV_H264_ERROR;
    int rc = avcodec_receive_frame(d->ctx, d->frame);
    if (rc == AVERROR(EAGAIN))
        return VV_H264_NO_PICTURE;
    if (rc < 0 || d->frame->decode_error_flags || (d->frame->flags & AV_FRAME_FLAG_CORRUPT) ||
        (d->frame->format != AV_PIX_FMT_YUV420P && d->frame->format != AV_PIX_FMT_YUVJ420P))
        return VV_H264_ERROR;
    return VV_H264_PICTURE;
}

static int ff_draw(void *dec, uint32_t *dst, int stride, int w, int h)
{
    ff_dec *d = dec;
    const AVFrame *f = d->frame;
    if (!f->data[0] || f->width < w || f->height < h)
        return -1;
    int full = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P;
    vv_i420_to_bgrx(f->data[0], f->linesize[0], f->data[1], f->linesize[1], f->data[2], f->linesize[2], dst, stride, w,
                    h, vv_yuv_matrix_for(full, f->colorspace == AVCOL_SPC_BT709));
    return 0;
}

const vv_h264_decoder *vv_h264_software(void)
{
    static const vv_h264_decoder api = {ff_create, ff_decode, ff_draw, NULL, ff_destroy};
    return &api;
}

#endif
