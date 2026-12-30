// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// iOS only, command line: runs the decoders of src/ on a test stream, as the core does.
// usage: devtest stream.vvh4 [-n loops] [-x]   (-x applies the app sandbox first)
// Checks that the NEON conversion gives the same pixels as the C one, then decodes with the chain
// (hardware, or software if it cannot) and compares every picture with the software decoder's.
#include "common.h"

#include "vv_h264.h"
#include "vv_yuv.h"

#include <dlfcn.h>

// vv_yuv.c built without NEON (see build.sh)
void c_i420_to_bgrx(const uint8_t *, int, const uint8_t *, int, const uint8_t *, int, uint32_t *, int, int, int,
                    const vv_yuv_matrix *);
static int conversion(void)
{
    enum { W = 133, H = 37, STRIDE = 140, CW = 67, CH = 19 };
    static uint8_t y[W * H], u[CW * CH], v[CW * CH];
    static uint32_t a[STRIDE * H], b[STRIDE * H];
    int bad = 0;
    for (int run = 0; run < 400; run++) {
        for (int i = 0; i < W * H; i++)
            y[i] = (uint8_t)rnd(run * 100003 + i);
        for (int i = 0; i < CW * CH; i++) {
            u[i] = (uint8_t)rnd(run * 7 + i * 3 + 1);
            v[i] = (uint8_t)rnd(run * 11 + i * 5 + 2);
        }
        const vv_yuv_matrix *m = vv_yuv_matrix_for(run & 1, run >> 1 & 1);
        c_i420_to_bgrx(y, W, u, CW, v, CW, a, STRIDE, W, H, m);
        vv_i420_to_bgrx(y, W, u, CW, v, CW, b, STRIDE, W, H, m);
        bad += memcmp(a, b, sizeof a) != 0;
    }
    printf("NEON against C conversion: %d differing pictures of 400\n", bad);
    return bad;
}

int main(int argc, char **argv)
{
    int loops = 1, boxed = 0, opt;
    while ((opt = getopt(argc, argv, "n:x")) != -1) {
        if (opt == 'n') loops = atoi(optarg);
        if (opt == 'x') boxed = 1;
    }
    if (optind >= argc)
        return fprintf(stderr, "usage: devtest stream [-n loops] [-x]\n"), 2;
    struct stream s = load_stream(argv[optind]);
    stay_awake();
    int bad = conversion();
    vv_h264_chain chain = { vv_h264_hardware(), vv_h264_software(), NULL, NULL, 0 };
    const vv_h264_decoder *sw = chain.fallback;
    printf("VideoToolbox %s\n", chain.preferred ? "loaded" : "not there");
    if (boxed) {
        int (*init)(const char *, uint64_t, char **) = dlsym(RTLD_DEFAULT, "sandbox_init");
        char *why = NULL;
        if (!init || init("container", 1, &why))
            return fprintf(stderr, "no sandbox\n"), 3;
        printf("in the container sandbox\n");
    }
    size_t pixels = (size_t)s.w * s.h;
    uint32_t *a = malloc(pixels * 4), *b = malloc(pixels * 4);
    uint32_t *dec_us = calloc(s.n * loops, 4), *draw_us = calloc(s.n * loops, 4), *sw_us = calloc(s.n * loops, 4);
    void *d = vv_h264_chain_decoder.create(&chain, s.w, s.h), *r = sw->create(NULL, s.w, s.h);
    int n = 0, failed = 0, hw = 0;
    double error = 0;
    for (int loop = 0; loop < loops; loop++)
        for (uint32_t i = 0; i < s.n; i++) {
            uint64_t t0 = now_us();
            if (vv_h264_chain_decoder.decode(d, s.data[i], s.len[i]) != VV_H264_PICTURE) {
                failed++;
                continue;
            }
            uint64_t t1 = now_us();
            if (vv_h264_chain_decoder.draw(d, a, s.w, s.w, s.h)) {
                failed++;
                continue;
            }
            uint64_t t2 = now_us();
            if (sw->decode(r, s.data[i], s.len[i]) != VV_H264_PICTURE || sw->draw(r, b, s.w, s.w, s.h)) {
                failed++;
                continue;
            }
            dec_us[n] = t1 - t0;
            draw_us[n] = t2 - t1;
            sw_us[n] = now_us() - t2;
            n++;
            hw += vv_h264_chain_decoder.hardware(d);
            uint64_t e = 0;
            for (size_t q = 0; q < pixels * 4; q++)
                if ((q & 3) != 3)
                    e += abs(((uint8_t *)a)[q] - ((uint8_t *)b)[q]);
            error += (double)e / (pixels * 3);
        }
    printf("%ux%u: %d pictures (%d from the hardware), %d failures\n", s.w, s.h, n, hw, failed);
    report("decode", dec_us, n);
    report("draw", draw_us, n);
    report("software", sw_us, n);
    printf("mean difference from the software decoder: %.3f levels\n", n ? error / n : -1);
    vv_h264_chain_decoder.destroy(d);
    sw->destroy(r);
    return bad || failed || !n;
}
