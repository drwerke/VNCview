// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Software decode of a stream file with FFmpeg's h264 decoder, then YUV 4:2:0 to BGRX as in the
// framebuffer of VNCview (NEON on ARM). Host and iOS.
// usage: swdecode stream.vvh4 [-n loops] [-r fps] [-l]     -l skips the loop filter (inexact)
#include "common.h"

#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#ifdef __ARM_NEON__
#include <arm_neon.h>
#endif

static inline uint8_t clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// BT.601, video or full range, 6 bit fixed point
struct coef { int yoff, y, rv, gu, gv, bu; };

static inline void pixel(const struct coef *c, int y, int u, int v, uint8_t *o)
{
    int l = (y - c->yoff) * c->y + 32;
    u -= 128;
    v -= 128;
    o[0] = clamp((l + c->bu * u) >> 6);
    o[1] = clamp((l - c->gu * u - c->gv * v) >> 6);
    o[2] = clamp((l + c->rv * v) >> 6);
    o[3] = 0;
}

static void convert(const AVFrame *f, uint32_t *dst, int w, int h)
{
    static const struct coef video = { 16, 75, 102, 25, 52, 129 }, full = { 0, 64, 90, 22, 46, 113 };
    const struct coef *c = f->color_range == AVCOL_RANGE_JPEG ? &full : &video;
    for (int row = 0; row < h; row += 2) {
        const uint8_t *y0 = f->data[0] + row * f->linesize[0], *y1 = y0 + f->linesize[0];
        const uint8_t *u = f->data[1] + row / 2 * f->linesize[1], *v = f->data[2] + row / 2 * f->linesize[2];
        uint8_t *d0 = (uint8_t *)(dst + (size_t)row * w), *d1 = d0 + (size_t)w * 4;
        int x = 0;
#ifdef __ARM_NEON__
        for (; x + 16 <= w; x += 16) {
            int16x8_t us = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(u + x / 2), vdup_n_u8(128)));
            int16x8_t vs = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(v + x / 2), vdup_n_u8(128)));
            int16x8x2_t r = vzipq_s16(vmulq_n_s16(vs, c->rv), vmulq_n_s16(vs, c->rv));
            int16x8_t g8 = vmlaq_n_s16(vmulq_n_s16(us, c->gu), vs, c->gv);
            int16x8x2_t g = vzipq_s16(g8, g8);
            int16x8x2_t b = vzipq_s16(vmulq_n_s16(us, c->bu), vmulq_n_s16(us, c->bu));
            for (int k = 0; k < 2; k++) {
                uint8x16_t yy = vld1q_u8((k ? y1 : y0) + x);
                int16x8_t lo = vmulq_n_s16(vreinterpretq_s16_u16(vsubl_u8(vget_low_u8(yy), vdup_n_u8(c->yoff))), c->y);
                int16x8_t hi = vmulq_n_s16(vreinterpretq_s16_u16(vsubl_u8(vget_high_u8(yy), vdup_n_u8(c->yoff))), c->y);
                uint8x16x4_t out;
                out.val[0] = vcombine_u8(vqrshrun_n_s16(vqaddq_s16(lo, b.val[0]), 6), vqrshrun_n_s16(vqaddq_s16(hi, b.val[1]), 6));
                out.val[1] = vcombine_u8(vqrshrun_n_s16(vqsubq_s16(lo, g.val[0]), 6), vqrshrun_n_s16(vqsubq_s16(hi, g.val[1]), 6));
                out.val[2] = vcombine_u8(vqrshrun_n_s16(vqaddq_s16(lo, r.val[0]), 6), vqrshrun_n_s16(vqaddq_s16(hi, r.val[1]), 6));
                out.val[3] = vdupq_n_u8(0);
                vst4q_u8((k ? d1 : d0) + x * 4, out);
            }
        }
#endif
        for (; x < w; x++) {
            pixel(c, y0[x], u[x / 2], v[x / 2], d0 + x * 4);
            pixel(c, y1[x], u[x / 2], v[x / 2], d1 + x * 4);
        }
    }
}

int main(int argc, char **argv)
{
    int loops = 1, fps = 0, skip = 0, opt;
    while ((opt = getopt(argc, argv, "n:r:l")) != -1) {
        if (opt == 'n') loops = atoi(optarg);
        if (opt == 'r') fps = atoi(optarg);
        if (opt == 'l') skip = 1;
    }
    if (optind >= argc)
        return fprintf(stderr, "usage: swdecode stream [-n loops] [-r fps] [-l]\n"), 2;
    struct stream s = load_stream(argv[optind]);
#ifdef __APPLE__
    stay_awake();
#endif
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    ctx->thread_count = 1;
    if (skip)
        ctx->skip_loop_filter = AVDISCARD_ALL;
    if (avcodec_open2(ctx, codec, NULL))
        return 1;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    uint32_t *fb = malloc((size_t)s.w * s.h * 4);
    uint32_t *dus = calloc(s.n * loops, 4), *cus = calloc(s.n * loops, 4), *tus = calloc(s.n * loops, 4);
    int n = 0, lost = 0, err_n = 0;
    double err_sum = 0, cpu0 = cpu_s();
    uint64_t wall0 = now_us();
    for (int loop = 0; loop < loops; loop++)
        for (uint32_t i = 0; i < s.n; i++) {
            if (fps) {
                int64_t wait = wall0 + (uint64_t)(loop * s.n + i) * 1000000 / fps - now_us();
                if (wait > 0)
                    usleep(wait);
            }
            pkt->data = s.data[i];
            pkt->size = s.len[i];
            uint64_t t0 = now_us();
            if (avcodec_send_packet(ctx, pkt) || avcodec_receive_frame(ctx, frame)) {
                lost++;
                continue;
            }
            uint64_t t1 = now_us();
            if (frame->width != (int)s.w || frame->height != (int)s.h)
                return fprintf(stderr, "picture is %dx%d\n", frame->width, frame->height), 1;
            if (!n)
                printf("profile %d level %d %s range=%s space=%s has_b=%d\n", ctx->profile, ctx->level,
                       av_get_pix_fmt_name(frame->format), av_color_range_name(frame->color_range),
                       av_color_space_name(frame->colorspace), ctx->has_b_frames);
            convert(frame, fb, s.w, s.h);
            uint64_t t2 = now_us();
            dus[n] = t1 - t0;
            cus[n] = t2 - t1;
            tus[n] = t2 - t0;
            n++;
            if (i % 30 == 0 && !fps && !loop) {
                uint32_t *ref = malloc((size_t)s.w * s.h * 4);
                screen(ref, s.w, s.w, s.h, i);
                uint64_t e = 0;
                for (size_t q = 0; q < (size_t)s.w * s.h * 4; q++)
                    if ((q & 3) != 3)
                        e += abs(((uint8_t *)ref)[q] - ((uint8_t *)fb)[q]);
                err_sum += (double)e / ((size_t)s.w * s.h * 3);
                err_n++;
                free(ref);
            }
        }
    double wall = (now_us() - wall0) / 1e6, cpu = cpu_s() - cpu0;
    printf("%ux%u: %d pictures, %d packets without a picture, loop filter %s\n", s.w, s.h, n, lost, skip ? "OFF" : "on");
    report("decode", dus, n);
    report("yuv>bgrx", cus, n);
    report("total", tus, n);
    if (err_n)
        printf("mean absolute error against the source: %.2f levels\n", err_sum / err_n);
    if (fps)
        printf("paced %d fps: CPU of this process %.1f%% of one core over %.1f s\n", fps, 100 * cpu / wall, wall);
    return 0;
}
