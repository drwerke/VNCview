// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Host: the reference decode of a test stream, straight from libavcodec, independent of the code in src/.
// usage: h264ref stream.vvh4 out.yuv
// out: u32 width, u32 height, u32 full range, u32 frames, then the Y, U and V planes of every frame.
#include <libavcodec/avcodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void plane(FILE *f, const uint8_t *p, int stride, int w, int h)
{
    for (int j = 0; j < h; j++)
        fwrite(p + (size_t)j * stride, 1, (size_t)w, f);
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    FILE *in = fopen(argv[1], "rb"), *out = fopen(argv[2], "wb");
    char magic[4];
    uint32_t head[3];
    if (!in || !out || fread(magic, 4, 1, in) != 1 || fread(head, 4, 3, in) != 3)
        return 1;
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    ctx->thread_count = 1;
    if (avcodec_open2(ctx, codec, NULL))
        return 1;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    uint32_t info[4] = {head[0], head[1], 0, 0};
    fwrite(info, 4, 4, out);
    for (uint32_t i = 0; i <= head[2]; i++) {
        uint32_t p[2] = {0, 0};
        uint8_t *data = NULL;
        if (i < head[2]) {
            if (fread(p, 4, 2, in) != 2 || p[0] > 1 << 22 || !(data = calloc(1, p[0] + AV_INPUT_BUFFER_PADDING_SIZE)) ||
                fread(data, 1, p[0], in) != p[0])
                return 1;
            pkt->data = data;
            pkt->size = (int)p[0];
        }
        if (avcodec_send_packet(ctx, data ? pkt : NULL))
            return 1;
        while (!avcodec_receive_frame(ctx, frame)) {
            if (frame->width != (int)head[0] || frame->height != (int)head[1])
                return 1;
            info[2] = frame->color_range == AVCOL_RANGE_JPEG;
            info[3]++;
            plane(out, frame->data[0], frame->linesize[0], frame->width, frame->height);
            for (int c = 1; c < 3; c++)
                plane(out, frame->data[c], frame->linesize[c], (frame->width + 1) / 2, (frame->height + 1) / 2);
        }
        free(data);
    }
    if (info[3] != head[2])
        return 1;
    fseek(out, 0, SEEK_SET);
    fwrite(info, 4, 4, out);
    fclose(out);
    fclose(in);
    avcodec_free_context(&ctx);
    av_packet_free(&pkt);
    av_frame_free(&frame);
    return 0;
}
