// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Shared by the benchmarks: synthetic screen content, the stream file and timing.
// Stream file: "VVH4" (or "VVHX" for the hard content), u32 width, u32 height, u32 frames, then for each frame the payload of an RFB
// Open H.264 rectangle as it is on the wire but little endian: u32 length, u32 flags, Annex B data.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>

static inline uint64_t now_us(void)
{
    struct timeval t;
    gettimeofday(&t, NULL);
    return (uint64_t)t.tv_sec * 1000000 + t.tv_usec;
}

static inline double cpu_s(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
}

static inline uint32_t rnd(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b;
    return x ^ x >> 16;
}

static int screen_hard;   // 1: the lower two thirds are a "video" (new 4x4 blocks every frame)

// A scrolling "page": text-like glyphs, coloured icons, one photo-like block, a fixed title bar.
static inline void screen(uint32_t *fb, int stride, int w, int h, int frame)
{
    int scroll = frame * 12, k = w / 320 > 1 ? 2 : 1;
    for (int y = 0; y < h; y++) {
        uint32_t *row = fb + (size_t)y * stride;
        if (y < 44 * k) {
            uint32_t g = 90 + y;
            for (int x = 0; x < w; x++)
                row[x] = g / 2 << 16 | g << 8 | (g + 60);
            continue;
        }
        int v = y + scroll, block = v / (88 * k), in = v % (88 * k);
        for (int x = 0; x < w; x++) {
            uint32_t p = block & 1 ? 0xf2f2f7 : 0xffffff;
            if (block % 7 == 3 && x > 16 * k) {                        // photo
                uint32_t n = rnd(x / 3 * 4099 + v / 3) & 31;
                p = (x * 255 / w) << 16 | (in * 255 / (88 * k)) << 8 | (120 + n);
            } else if (x >= 12 * k && x < 70 * k && in >= 16 * k && in < 74 * k) {
                p = rnd(block) & 0xffffff;                              // icon
                p += (in / 4) * 0x010101 & 0x1f1f1f;
            } else if (x >= 82 * k && x < w - 12 * k && in >= 10 * k) {
                int line = (in - 10 * k) / (15 * k), gy = (in - 10 * k) % (15 * k) / k;
                int gx = (x - 82 * k) / k, ch = gx / 7, cx = gx % 7;
                if (line < 5 && gy < 9 && cx < 5 && rnd(block * 997 + line * 131 + ch) % 6 &&
                    rnd((rnd(block * 997 + line * 131 + ch) % 64) * 64 + gy * 8 + cx) % 100 < 45)
                    p = line ? 0x555555 : 0x000000;
            }
            if (in == 0)
                p = 0xc8c7cc;
            if (screen_hard && y > h / 3) {
                uint32_t n = rnd((x + frame * 3) / 4 * 4099 + y / 4 * 131 + frame * 7919);
                p = ((x + frame * 8) & 255) << 16 | ((y + frame * 5) & 255) << 8 | (n & 127);
                p ^= n >> 3 & 0x3f3f3f;
            }
            row[x] = p;
        }
    }
}

struct stream { uint32_t w, h, n; uint8_t **data; uint32_t *len, *flags; };

static inline struct stream load_stream(const char *path)
{
    struct stream s = { 0 };
    FILE *f = fopen(path, "rb");
    char magic[4];
    if (!f || fread(magic, 4, 1, f) != 1 || memcmp(magic, "VVH", 3) || fread(&s.w, 4, 3, f) != 3 ||
        s.w > 4096 || s.h > 4096 || s.n > 10000) {
        fprintf(stderr, "bad stream %s\n", path);
        exit(1);
    }
    screen_hard = magic[3] == 'X';
    s.data = calloc(s.n, sizeof *s.data);
    s.len = calloc(s.n, 4);
    s.flags = calloc(s.n, 4);
    for (uint32_t i = 0; i < s.n; i++) {
        if (fread(&s.len[i], 4, 1, f) != 1 || fread(&s.flags[i], 4, 1, f) != 1 || s.len[i] > 8u << 20 ||
            !(s.data[i] = calloc(1, s.len[i] + 64)) || fread(s.data[i], 1, s.len[i], f) != s.len[i]) {
            fprintf(stderr, "truncated stream\n");
            exit(1);
        }
    }
    fclose(f);
    return s;
}

static inline int cmp_u32(const void *a, const void *b)
{
    return *(const uint32_t *)a < *(const uint32_t *)b ? -1 : *(const uint32_t *)a > *(const uint32_t *)b;
}

static inline void report(const char *name, uint32_t *us, int n)
{
    uint64_t sum = 0;
    if (!n)
        return;
    for (int i = 0; i < n; i++)
        sum += us[i];
    qsort(us, n, 4, cmp_u32);
    printf("%-10s mean %6.2f ms  median %6.2f  p95 %6.2f  max %6.2f\n", name, sum / 1000.0 / n,
           us[n / 2] / 1000.0, us[n * 95 / 100] / 1000.0, us[n - 1] / 1000.0);
}

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
extern int IOPMAssertionCreateWithName(CFStringRef, uint32_t, CFStringRef, uint32_t *);
static inline void stay_awake(void)
{
    uint32_t id;
    IOPMAssertionCreateWithName(CFSTR("PreventUserIdleSystemSleep"), 255, CFSTR("vvh264 bench"), &id);
}
#endif
