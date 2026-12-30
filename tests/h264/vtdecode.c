// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// iOS only. Hardware decode of a stream file with the private VideoToolbox of iOS 6.
// usage: vtdecode stream.vvh4 [-n loops] [-r fps] [-f bgra|420v] [-x]
//   -r paces the decode as a live stream and reports the CPU used; -x applies the app sandbox first.
// The declarations of the private functions are those of the public API of iOS 8, without the
// later arguments that iOS 6 does not have.
#include "common.h"

#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <dlfcn.h>

typedef void *SessionRef;
typedef struct {
    void (*fn)(void *, void *, OSStatus, uint32_t, CVImageBufferRef, CMTime, CMTime);
    void *ref;
} Callback;

static OSStatus (*Create)(CFAllocatorRef, CMVideoFormatDescriptionRef, CFDictionaryRef, CFDictionaryRef,
                          const Callback *, SessionRef *);
static OSStatus (*Decode)(SessionRef, CMSampleBufferRef, uint32_t, void *, uint32_t *);
static OSStatus (*Wait)(SessionRef);
static void (*Invalidate)(SessionRef);
static OSStatus (*Copy)(SessionRef, CFStringRef, CFAllocatorRef, void *);

static uint32_t *fb;
static int width, height, got, failed, bad_status, check;
static uint32_t copy_us;
static double err_sum;
static int err_n, current;

static void output(void *ref, void *frame, OSStatus status, uint32_t flags, CVImageBufferRef img, CMTime pts, CMTime dur)
{
    if (status || !img) {
        failed++;
        bad_status = status;
        return;
    }
    if (!got)
        printf("output format '%.4s'\n", (const char *)&(uint32_t){ CFSwapInt32(CVPixelBufferGetPixelFormatType(img)) });
    uint64_t t = now_us();
    CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
    if (CVPixelBufferGetPixelFormatType(img) == kCVPixelFormatType_32BGRA) {
        const uint8_t *p = CVPixelBufferGetBaseAddress(img);
        size_t stride = CVPixelBufferGetBytesPerRow(img);
        for (int y = 0; y < height; y++)
            memcpy(fb + (size_t)y * width, p + y * stride, width * 4);
    }
    CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
    copy_us = now_us() - t;
    got++;
}

// the next NAL unit of an Annex B buffer
static const uint8_t *nal(const uint8_t **p, const uint8_t *end, size_t *len)
{
    const uint8_t *a = *p;
    while (a + 3 <= end && !(a[0] == 0 && a[1] == 0 && a[2] == 1))
        a++;
    if (a + 3 > end)
        return NULL;
    a += 3;
    const uint8_t *b = a;
    while (b + 3 <= end && !(b[0] == 0 && b[1] == 0 && (b[2] == 1 || (b[2] == 0 && b + 4 <= end && b[3] == 1))))
        b++;
    if (b + 3 > end)
        b = end;
    *len = b - a;
    *p = b;
    return a;
}

static CFDictionaryRef dict(const void *k, const void *v)
{
    return CFDictionaryCreate(NULL, &k, &v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}

int main(int argc, char **argv)
{
    int loops = 1, fps = 0, pixel = kCVPixelFormatType_32BGRA, boxed = 0, opt;
    while ((opt = getopt(argc, argv, "n:r:f:x")) != -1) {
        if (opt == 'n') loops = atoi(optarg);
        if (opt == 'r') fps = atoi(optarg);
        if (opt == 'f' && !strcmp(optarg, "420v")) pixel = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        if (opt == 'x') boxed = 1;
    }
    if (optind >= argc)
        return fprintf(stderr, "usage: vtdecode stream [-n loops] [-r fps] [-f bgra|420v] [-x]\n"), 2;
    struct stream s = load_stream(argv[optind]);
    width = s.w;
    height = s.h;
    fb = malloc((size_t)width * height * 4);
    stay_awake();

    void *vt = dlopen("/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox", RTLD_LAZY);
    if (!vt)
        return fprintf(stderr, "no VideoToolbox\n"), 1;
    Create = dlsym(vt, "VTDecompressionSessionCreate");
    Decode = dlsym(vt, "VTDecompressionSessionDecodeFrame");
    Wait = dlsym(vt, "VTDecompressionSessionWaitForAsynchronousFrames");
    Invalidate = dlsym(vt, "VTDecompressionSessionInvalidate");
    Copy = dlsym(vt, "VTSessionCopyProperty");
    if (boxed) {
        int (*init)(const char *, uint64_t, char **) = dlsym(RTLD_DEFAULT, "sandbox_init");
        char *why = NULL;
        int r = init ? init("container", 1, &why) : -2;
        printf("sandbox_init(container): %d %s\n", r, why ? why : "");
        if (r)
            return 3;
    }

    SessionRef session = NULL;
    CMVideoFormatDescriptionRef format = NULL;
    uint8_t *avcc_frame = malloc(2 << 20);
    uint32_t *dus = calloc(s.n * loops, 4), *cus = calloc(s.n * loops, 4);
    int n = 0, sync_output = 0;
    double cpu0 = cpu_s();
    uint64_t wall0 = now_us();
    for (int loop = 0; loop < loops; loop++)
        for (uint32_t i = 0; i < s.n; i++) {
            if (fps) {
                int64_t wait = wall0 + (uint64_t)n * 1000000 / fps - now_us();
                if (wait > 0)
                    usleep(wait);
            }
            const uint8_t *p = s.data[i], *end = p + s.len[i], *u, *sps = NULL, *pps = NULL;
            size_t len, sps_len = 0, pps_len = 0, at = 0;
            uint64_t t = now_us();
            while ((u = nal(&p, end, &len))) {
                if (!len) continue;
                int type = u[0] & 31;
                if (type == 7) { sps = u; sps_len = len; }
                else if (type == 8) { pps = u; pps_len = len; }
                else {
                    for (int b = 0; b < 4; b++)
                        avcc_frame[at++] = len >> (24 - 8 * b);
                    memcpy(avcc_frame + at, u, len);
                    at += len;
                }
            }
            if (sps && pps && (!session || (s.flags[i] & 3))) {
                if (session) { Wait(session); Invalidate(session); CFRelease(session); CFRelease(format); session = NULL; }
                uint8_t box[512] = { 1, sps[1], sps[2], sps[3], 0xff, 0xe1, sps_len >> 8, sps_len };
                size_t b = 8;
                memcpy(box + b, sps, sps_len); b += sps_len;
                box[b++] = 1; box[b++] = pps_len >> 8; box[b++] = pps_len;
                memcpy(box + b, pps, pps_len); b += pps_len;
                CFDictionaryRef atoms = dict(CFSTR("avcC"), CFDataCreate(NULL, box, b));
                CFDictionaryRef ext = dict(CFSTR("SampleDescriptionExtensionAtoms"), atoms);
                OSStatus st = CMVideoFormatDescriptionCreate(NULL, 'avc1', width, height, ext, &format);
                if (st)
                    return fprintf(stderr, "format description: %d\n", (int)st), 1;
                CFNumberRef pf = CFNumberCreate(NULL, kCFNumberIntType, &pixel);
                const void *k[] = { kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferIOSurfacePropertiesKey };
                const void *v[] = { pf, CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks) };
                CFDictionaryRef attr = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
                Callback cb = { output, NULL };
                uint64_t c0 = now_us();
                st = Create(NULL, format, NULL, attr, &cb, &session);
                printf("VTDecompressionSessionCreate: %d (SPS profile %d level %d) in %.1f ms\n", (int)st, sps[1], sps[3], (now_us() - c0) / 1000.0);
                if (st || !session)
                    return 1;
                CFBooleanRef hw = NULL;
                if (Copy && !Copy(session, CFSTR("UsingHardwareAcceleratedVideoDecoder"), NULL, &hw) && hw)
                    printf("hardware accelerated: %d\n", CFBooleanGetValue(hw));
                t = now_us();                   // session setup is not part of the first frame
            }
            if (!session || !at)
                continue;
            CMBlockBufferRef block = NULL;
            CMSampleBufferRef sample = NULL;
            CMBlockBufferCreateWithMemoryBlock(NULL, avcc_frame, at, kCFAllocatorNull, NULL, 0, at, 0, &block);
            CMSampleBufferCreate(NULL, block, true, NULL, NULL, format, 1, 0, NULL, 1, &at, &sample);
            int before = got;
            uint32_t info = 0;
            copy_us = 0;
            OSStatus st = Decode(session, sample, 0, NULL, &info);
            sync_output += got > before;
            Wait(session);
            uint32_t total = now_us() - t;
            if (st && ++failed < 4)
                fprintf(stderr, "decode %u: %d\n", i, (int)st);
            if (got > before) {
                dus[n] = total - copy_us;
                cus[n] = copy_us;
                n++;
                // every 30th frame against the source picture
                if (i % 30 == 0 && pixel == kCVPixelFormatType_32BGRA && !fps) {
                    uint32_t *ref = malloc((size_t)width * height * 4);
                    screen(ref, width, width, height, i);
                    uint64_t e = 0;
                    for (size_t q = 0; q < (size_t)width * height * 4; q++)
                        if ((q & 3) != 3)
                            e += abs(((uint8_t *)ref)[q] - ((uint8_t *)fb)[q]);
                    err_sum += (double)e / ((size_t)width * height * 3);
                    err_n++;
                    free(ref);
                }
            }
            CFRelease(sample);
            CFRelease(block);
        }
    double wall = (now_us() - wall0) / 1e6, cpu = cpu_s() - cpu0;
    printf("%ux%u: %d pictures out, %d errors (last status %d), %d delivered inside DecodeFrame\n",
           s.w, s.h, got, failed, bad_status, sync_output);
    report("decode", dus, n);
    report("copy", cus, n);
    if (err_n)
        printf("mean absolute error against the source: %.2f levels\n", err_sum / err_n);
    if (fps)
        printf("paced %d fps: CPU of this process %.1f%% of one core over %.1f s\n", fps, 100 * cpu / wall, wall);
    if (session) { Invalidate(session); CFRelease(session); }
    return got ? 0 : 1;
}
