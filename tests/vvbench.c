// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Benchmark client around the core, for the host and for a jailbroken device.
// usage: vvbench host port [-P passwordfile] [-t seconds] [-m lockstep|pipeline|fence|continuous]
//                [-e tight|zrle|jpeg] [-s] [-o screen.ppm]
//   -m lockstep    one request after each decoded update (the old loop)
//   -m pipeline    request on each update header, ContinuousUpdates not offered
//   -m fence       pipeline, with Fence offered but not ContinuousUpdates
//   -m continuous  everything offered (default)
//   -s             SENDS INPUT: horizontal drags (left, then right, in pairs) across the middle of
//                  the screen, so that a home screen changes while measuring
// Tight is lossless; -e jpeg (iOS only) asks for quality 6 and decodes with ImageIO as the app does.
// Host:  gcc -std=c99 -O2 -I../src vvbench.c ../src/*.c -lz -lpthread -o build/vvbench
// armv7: clang with the FLAGS and SAFE options of the Makefile, -O2 -Isrc, then ldid -S, linking
//        -lz -framework CoreFoundation -framework CoreGraphics -framework ImageIO -framework IOKit

#include "vv_internal.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

// IOKit, to keep the device from idle sleep while measuring
extern int IOPMAssertionCreateWithName(CFStringRef, uint32_t, CFStringRef, uint32_t *);

static int decode_jpeg(void *ctx, const uint8_t *data, size_t len, uint32_t *dst, int stride, int w, int h)
{
    (void)ctx;
    int result = -1;
    CFDataRef cf = CFDataCreateWithBytesNoCopy(NULL, data, (CFIndex)len, kCFAllocatorNull);
    CGImageSourceRef src = cf ? CGImageSourceCreateWithData(cf, NULL) : NULL;
    CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, NULL) : NULL;
    if (img && CGImageGetWidth(img) == (size_t)w && CGImageGetHeight(img) == (size_t)h) {
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        CGContextRef c = CGBitmapContextCreate(dst, w, h, 8, (size_t)stride * 4, rgb,
                                               kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaNoneSkipFirst);
        if (c) {
            CGContextSetBlendMode(c, kCGBlendModeCopy);
            CGContextDrawImage(c, CGRectMake(0, 0, w, h), img);
            CGContextRelease(c);
            result = 0;
        }
        CGColorSpaceRelease(rgb);
    }
    if (img)
        CGImageRelease(img);
    if (src)
        CFRelease(src);
    if (cf)
        CFRelease(cf);
    return result;
}
#endif

static vv_client *client;
static double seconds = 10;
static int swipe;
static uint64_t pixels;
static int done; // atomic

static void on_update(void *ctx, int x, int y, int w, int h)
{
    (void)ctx;
    (void)x;
    (void)y;
    pixels += (uint64_t)w * h;
}

static void sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }

static void drag(int from, int to, int y)
{
    for (int i = 0; i <= 16; i++) {
        vv_client_pointer(client, from + (to - from) * i / 16, y, VV_BTN_LEFT);
        sleep_ms(25);
    }
    vv_client_pointer(client, to, y, 0);
}

static void *measure(void *arg)
{
    (void)arg;
    int w = 0, h = 0;
    vv_client_lock(client);
    vv_client_fb(client, &w, &h);
    vv_client_unlock(client);
    sleep_ms(1500); // let the first full screen arrive

    vv_stats a, b;
    uint64_t pa, t0;
    struct rusage ra, rb;
    vv_client_get_stats(client, &a);
    pa = pixels;
    getrusage(RUSAGE_SELF, &ra);
    t0 = vv_now_us();
    for (int i = 0; vv_now_us() - t0 < (uint64_t)(seconds * 1e6) || (swipe && (i & 1)); i++) {
        if (swipe) {
            int left = w * 85 / 100, right = w * 15 / 100;
            drag(i & 1 ? right : left, i & 1 ? left : right, h / 2);
            sleep_ms(250);
        } else {
            sleep_ms(100);
        }
    }
    double t = (double)(vv_now_us() - t0) / 1e6;
    vv_client_get_stats(client, &b);
    getrusage(RUSAGE_SELF, &rb);
    double cpu = (rb.ru_utime.tv_sec - ra.ru_utime.tv_sec) + (rb.ru_stime.tv_sec - ra.ru_stime.tv_sec) +
                 (rb.ru_utime.tv_usec - ra.ru_utime.tv_usec + rb.ru_stime.tv_usec - ra.ru_stime.tv_usec) / 1e6;
    double frames = (double)(b.frames - a.frames), n = frames ? frames : 1;
    printf("size %dx%d continuous %d fences %u\n", w, h, b.continuous, (unsigned)b.fences);
    printf("seconds %.1f frames %.0f fps %.1f KB/s %.0f KB/frame %.1f kpixel/frame %.0f\n", t, frames, frames / t,
           (b.bytes_in - a.bytes_in) / 1024.0 / t, (b.bytes_in - a.bytes_in) / 1024.0 / n,
           (pixels - pa) / 1000.0 / n);
    printf("decode_ms/frame %.1f receive_wait_ms/frame %.1f cpu %.0f%%\n", (b.busy_us - a.busy_us) / 1000.0 / n,
           (b.wait_us - a.wait_us) / 1000.0 / n, cpu / t * 100);
    __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
    vv_client_stop(client);
    return NULL;
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    if (argc < 3)
        return 2;
    const char *mode = "continuous", *enc = "tight", *dump = NULL;
    static char password[64];
    for (int i = 3; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "-P")) {
            FILE *f = fopen(v, "r");
            if (!f || !fgets(password, sizeof(password), f))
                return 2;
            fclose(f);
            password[strcspn(password, "\r\n")] = 0;
            i++;
        } else if (!strcmp(a, "-t"))
            seconds = atof(v), i++;
        else if (!strcmp(a, "-m"))
            mode = v, i++;
        else if (!strcmp(a, "-e"))
            enc = v, i++;
        else if (!strcmp(a, "-o"))
            dump = v, i++;
        else if (!strcmp(a, "-s"))
            swipe = 1;
        else
            return 2;
    }

    vv_callbacks cb = {0};
    cb.update = on_update;
    vv_options opt;
    vv_options_default(&opt);
    opt.flow_control = 1; // offered; the benchmark modes decide what is used
    int jpeg = !strcmp(enc, "jpeg");
#ifdef __APPLE__
    cb.decode_jpeg = jpeg ? decode_jpeg : NULL;
    uint32_t assertion;
    IOPMAssertionCreateWithName(CFSTR("PreventUserIdleSystemSleep"), 255, CFSTR("vvbench"), &assertion);
#else
    if (jpeg) {
        fprintf(stderr, "-e jpeg needs the iOS build\n");
        return 2;
    }
#endif
    client = vv_client_new(&cb, &opt);
    if (!client)
        return 2;
    static int32_t list[16];
    int n = 0;
    list[n++] = !strcmp(enc, "zrle") ? 16 : 7;
    list[n++] = -223;
    list[n++] = -308;
    list[n++] = -224;
    list[n++] = -250; // compression level 6
    if (jpeg)
        list[n++] = -32 + 6;
    if (!strcmp(mode, "continuous") || !strcmp(mode, "fence"))
        list[n++] = -312;
    if (!strcmp(mode, "continuous"))
        list[n++] = -313;
    client->test_encodings = list;
    client->n_encodings = n;
    client->lockstep = !strcmp(mode, "lockstep");

    uint64_t t0 = vv_now_us();
    if (vv_client_connect(client, argv[1], atoi(argv[2]), 8)) {
        fprintf(stderr, "%s\n", vv_client_error(client));
        return 1;
    }
    double connect_ms = (vv_now_us() - t0) / 1000.0;
    if (vv_client_handshake(client, password)) {
        fprintf(stderr, "%s\n", vv_client_error(client));
        return 1;
    }
    printf("mode %s encoding %s connect_rtt_ms %.0f\n", mode, enc, connect_ms);
    pthread_t thread;
    if (pthread_create(&thread, NULL, measure, NULL))
        return 2;
    vv_client_run(client);
    int ok = __atomic_load_n(&done, __ATOMIC_ACQUIRE);
    if (!ok) {
        fprintf(stderr, "%s\n", vv_client_error(client));
        return 1; // without joining: it may be sleeping for the whole run
    }
    pthread_join(thread, NULL);
    if (dump) {
        int w, h;
        const uint32_t *fb = vv_client_fb(client, &w, &h);
        FILE *f = fopen(dump, "wb");
        if (fb && f) {
            fprintf(f, "P6\n%d %d\n255\n", w, h);
            for (int i = 0; i < w * h; i++) {
                uint8_t rgb[3] = {(uint8_t)(fb[i] >> 16), (uint8_t)(fb[i] >> 8), (uint8_t)fb[i]};
                fwrite(rgb, 3, 1, f);
            }
            fclose(f);
        }
    }
    vv_client_free(client);
    return 0;
}
