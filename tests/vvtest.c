// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Host test client around the core. usage: vvtest host port [options]
// Prints what happened as "key value" lines and dumps the final framebuffer.

#include "vv_internal.h"
#include "vv_h264.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static vv_client *client;
static uint32_t *shadow;
static int shadow_w, shadow_h;
static int frames, input, stop_after = -1;
static float max_fps, max_kbps;
static pthread_t helper;
static int helper_started;
static struct timespec stopped_at;

static void sleep_ms(int ms)
{
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000};
    nanosleep(&ts, NULL);
}

static void on_resize(void *ctx, int w, int h)
{
    (void)ctx;
    free(shadow);
    shadow = calloc((size_t)w * h, 4);
    shadow_w = w;
    shadow_h = h;
    printf("resize %d %d\n", w, h);
}

static void on_update(void *ctx, int x, int y, int w, int h)
{
    (void)ctx;
    int fw, fh;
    vv_client_lock(client);
    const uint32_t *fb = vv_client_fb(client, &fw, &fh);
    if (fw == shadow_w && fh == shadow_h && x >= 0 && y >= 0 && x + w <= fw && y + h <= fh)
        for (int j = y; j < y + h; j++)
            memcpy(shadow + (size_t)j * fw + x, fb + (size_t)j * fw + x, (size_t)w * 4);
    else
        printf("bad_update %d %d %d %d\n", x, y, w, h);
    vv_client_unlock(client);
}

static void *send_input(void *arg)
{
    (void)arg;
    vv_client_pointer(client, -5, 9999, VV_BTN_LEFT | VV_BTN_WHEEL_DOWN);
    vv_client_key(client, vv_keysym_from_unicode('a'), 1);
    vv_client_key(client, vv_keysym_from_unicode('a'), 0);
    vv_client_cut_text(client, "h\xe9llo", 5);
    vv_client_request_full(client);
    return NULL;
}

static void on_frame(void *ctx)
{
    (void)ctx;
    frames++;
    vv_stats now;
    vv_client_get_stats(client, &now);
    max_fps = now.fps > max_fps ? now.fps : max_fps;
    max_kbps = now.kbps > max_kbps ? now.kbps : max_kbps;
    if (input && frames == 1) {
        pthread_create(&helper, NULL, send_input, NULL);
        helper_started = 1;
    }
}

static void on_bell(void *ctx)
{
    (void)ctx;
    printf("bell 1\n");
}

static void on_cut(void *ctx, const char *s, size_t len)
{
    (void)ctx;
    printf("cut_len %zu\ncut ", len);
    for (size_t i = 0; i < len && i < 64; i++)
        printf("%02x", (unsigned char)s[i]);
    printf("\n");
}

// Fake decoder: the data must start with "FAKEJPEG"; the rectangle becomes 0x112233.
static int fake_jpeg(void *ctx, const uint8_t *data, size_t len, uint32_t *dst, int stride, int w, int h)
{
    (void)ctx;
    if (len < 8 || memcmp(data, "FAKEJPEG", 8))
        return -1;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            dst[j * stride + i] = 0x112233;
    return 0;
}

// A fake "hardware" decoder for the chain: --h264-hw MODE.
static const char *hw_mode;
static int hw_calls;

static void *fake_create(void *ctx, int w, int h)
{
    (void)ctx, (void)w, (void)h;
    return strcmp(hw_mode, "nocreate") ? malloc(1) : NULL;
}

static int fake_decode(void *dec, const uint8_t *data, size_t len)
{
    (void)dec, (void)data, (void)len;
    hw_calls++;
    if (!strcmp(hw_mode, "unavailable"))
        return VV_H264_UNAVAILABLE;
    return hw_calls > 3 ? VV_H264_ERROR : VV_H264_PICTURE;
}

static int fake_draw(void *dec, uint32_t *dst, int stride, int w, int h)
{
    (void)dec;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            dst[j * stride + i] = 0x00ff00;
    return 0;
}

static int fake_hardware(void *dec)
{
    (void)dec;
    return 1;
}

static void fake_destroy(void *dec) { free(dec); }

static const vv_h264_decoder fake_decoder = {fake_create, fake_decode, fake_draw, fake_hardware, fake_destroy};

static void *stopper(void *arg)
{
    (void)arg;
    sleep_ms(stop_after);
    clock_gettime(CLOCK_MONOTONIC, &stopped_at);
    vv_client_stop(client);
    return NULL;
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc == 2 && !strcmp(argv[1], "--h264-available"))
        return vv_h264_software() ? 0 : 1;
    if (argc < 3)
        return 2;
    static vv_h264_chain chain;
    int h264 = 0, h264_max = 1 << 30;
    const char *password = NULL, *dump = NULL;
    static int32_t encodings[16];
    int n_encodings = 0;
    vv_options opt;
    vv_options_default(&opt);
    opt.flow_control = 1; // the tests exercise Fence/ContinuousUpdates; --no-flow gives the app default
    vv_callbacks cb = {NULL, on_resize, on_update, on_frame, on_bell, on_cut, NULL, NULL, NULL};

    for (int i = 3; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "-p"))
            password = v, i++;
        else if (!strcmp(a, "-o"))
            dump = v, i++;
        else if (!strcmp(a, "--jpeg"))
            cb.decode_jpeg = fake_jpeg;
        else if (!strcmp(a, "-q"))
            opt.jpeg_quality = atoi(v), i++;
        else if (!strcmp(a, "--h264"))
            h264 = 1;
        else if (!strcmp(a, "--h264-max"))
            h264_max = atoi(v), i++;
        else if (!strcmp(a, "--h264-hw"))
            hw_mode = v, i++;
        else if (!strcmp(a, "--input"))
            input = 1;
        else if (!strcmp(a, "--view-only"))
            opt.view_only = 1;
        else if (!strcmp(a, "--no-flow"))
            opt.flow_control = 0;
        else if (!strcmp(a, "--exclusive"))
            opt.shared = 0;
        else if (!strcmp(a, "--stop-after"))
            stop_after = atoi(v), i++;
        else if (!strcmp(a, "--encodings")) {
            char *s = argv[++i];
            for (char *t = strtok(s, ","); t && n_encodings < 16; t = strtok(NULL, ","))
                encodings[n_encodings++] = atoi(t);
        } else
            return 2;
    }

    if (h264) {
        chain.fallback = vv_h264_software();
        chain.preferred = hw_mode ? &fake_decoder : NULL;
        cb.h264 = &vv_h264_chain_decoder;
        cb.h264_ctx = &chain;
        opt.h264_max_pixels = h264_max;
    }

    client = vv_client_new(&cb, &opt);
    if (!client)
        return 2;
    client->test_encodings = encodings;
    client->n_encodings = n_encodings;

    pthread_t st;
    if (stop_after >= 0)
        pthread_create(&st, NULL, stopper, NULL);

    if (vv_client_connect(client, argv[1], atoi(argv[2]), 5) == 0 && vv_client_handshake(client, password) == 0) {
        const unsigned char *name = (const unsigned char *)vv_client_desktop_name(client);
        printf("name ");
        while (*name)
            printf("%02x", *name++);
        printf("\n");
        vv_client_run(client);
    }
    if (stop_after >= 0) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        pthread_join(st, NULL);
        if (vv_client_errcode(client) == VV_ERR_STOPPED)
            printf("stop_ms %ld\n", (now.tv_sec - stopped_at.tv_sec) * 1000 + (now.tv_nsec - stopped_at.tv_nsec) / 1000000);
    }
    if (helper_started)
        pthread_join(helper, NULL);

    vv_stats stats;
    vv_client_get_stats(client, &stats);
    printf("h264 %d %u %.2f\nh264_hw %d\n", stats.h264, (unsigned)stats.h264_frames, (double)stats.h264_ms, hw_calls);
    printf("continuous %d\nfences %u\n", stats.continuous, (unsigned)stats.fences);
    printf("max_rate %d %d\n", (int)max_fps, (int)max_kbps);
    printf("rtt %u %u %u %u %d\n", (unsigned)stats.rtt_samples, (unsigned)stats.rtt_us, (unsigned)stats.rtt_min_us,
           (unsigned)stats.rtt_avg_us, stats.fence);
    printf("frames %d\nbytes %llu\n", frames, (unsigned long long)vv_client_bytes_in(client));
    int w, h;
    const uint32_t *fb = vv_client_fb(client, &w, &h);
    if (fb) {
        printf("shadow %s\n",
               shadow && w == shadow_w && h == shadow_h && !memcmp(shadow, fb, (size_t)w * h * 4) ? "ok" : "differs");
        if (dump) {
            FILE *f = fopen(dump, "wb");
            if (!f)
                return 2;
            uint32_t size[2] = {(uint32_t)w, (uint32_t)h};
            fwrite(size, 4, 2, f);
            fwrite(fb, 4, (size_t)w * h, f);
            fclose(f);
        }
    }
    printf("end %d %s\n", (int)vv_client_errcode(client), vv_client_error(client));
    vv_client_free(client);
    free(shadow);
    return 0;
}
