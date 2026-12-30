// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// iOS only. Makes the test stream with the hardware encoder, set up as iVNC does (src/ios_video.c,
// src/video_params.c, src/annexb.c of iVNC), and measures what the same frames cost as full screen
// JPEG and zlib, for comparison with Tight.
// usage: mkstream out.vvh4 width height frames bitrate [hard]
#include "common.h"
#include "annexb.h"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <ImageIO/ImageIO.h>
#include <dlfcn.h>
#include <zlib.h>

typedef void *SessionRef;
typedef void (*OutputCallback)(void *, void *, OSStatus, uint32_t, CMSampleBufferRef);

static uint8_t *out, *sample;
static size_t room = 2 << 20;
static long out_len;
static int length_size = 4;

static void encoded(void *c, void *f, OSStatus status, uint32_t flags, CMSampleBufferRef b)
{
    if (status || !b)
        return;
    CFArrayRef list = CMSampleBufferGetSampleAttachmentsArray(b, false);
    int key = !list || !CFDictionaryContainsKey(CFArrayGetValueAtIndex(list, 0), kCMSampleAttachmentKey_NotSync);
    long at = 0;
    if (key) {
        CFDictionaryRef atoms = CMFormatDescriptionGetExtension(CMSampleBufferGetFormatDescription(b),
                                                                CFSTR("SampleDescriptionExtensionAtoms"));
        CFDataRef avcc = CFDictionaryGetValue(atoms, CFSTR("avcC"));
        at = annexb_headers(CFDataGetBytePtr(avcc), CFDataGetLength(avcc), &length_size, out, room);
    }
    CMBlockBufferRef data = CMSampleBufferGetDataBuffer(b);
    size_t len = CMBlockBufferGetDataLength(data);
    if (at < 0 || len > room || CMBlockBufferCopyDataBytes(data, 0, len, sample))
        return;
    long body = annexb_frame(sample, len, length_size, out + at, room - at);
    if (body > 0)
        out_len = at + body;
}

// full screen Tight JPEG as VNCview decodes it (ImageIO), and lossless zlib (level 6)
static void tight(uint32_t *fb, int w, int h, uint32_t *dst, uint32_t *us, uint32_t *bytes, uint32_t *zbytes, uint32_t *zus)
{
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(fb, w, h, 8, w * 4, cs, kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
    CGImageRef img = CGBitmapContextCreateImage(ctx);
    CFMutableDataRef jpeg = CFDataCreateMutable(NULL, 0);
    CGImageDestinationRef d = CGImageDestinationCreateWithData(jpeg, CFSTR("public.jpeg"), 1, NULL);
    float q = 0.75f;
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberFloatType, &q);
    const void *k[] = { kCGImageDestinationLossyCompressionQuality }, *v[] = { n };
    CFDictionaryRef opt = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CGImageDestinationAddImage(d, img, opt);
    CGImageDestinationFinalize(d);
    *bytes = CFDataGetLength(jpeg);

    uint64_t t = now_us();
    CGImageSourceRef src = CGImageSourceCreateWithData(jpeg, NULL);
    CGImageRef back = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    CGContextRef to = CGBitmapContextCreate(dst, w, h, 8, w * 4, cs, kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
    CGContextDrawImage(to, CGRectMake(0, 0, w, h), back);
    *us = now_us() - t;

    uLongf zn = compressBound(w * h * 4);
    uint8_t *z = malloc(zn);
    compress2(z, &zn, (const uint8_t *)fb, (uLong)w * h * 4, 6);
    *zbytes = zn;
    t = now_us();
    uLongf un = (uLongf)w * h * 4;
    uncompress((uint8_t *)dst, &un, z, zn);
    *zus = now_us() - t;
    free(z);
    CFRelease(opt); CFRelease(n); CFRelease(d); CFRelease(jpeg); CFRelease(src);
    CGImageRelease(img); CGImageRelease(back); CGContextRelease(ctx); CGContextRelease(to); CGColorSpaceRelease(cs);
}

int main(int argc, char **argv)
{
    if (argc < 6)
        return fprintf(stderr, "usage: mkstream out w h frames bitrate\n"), 2;
    int w = atoi(argv[2]), h = atoi(argv[3]), frames = atoi(argv[4]), rate = atoi(argv[5]), fps = 20;
    screen_hard = argc > 6;
    stay_awake();
    void *vt = dlopen("/System/Library/PrivateFrameworks/VideoToolbox.framework/VideoToolbox", RTLD_LAZY);
    if (!vt)
        vt = dlopen("/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox", RTLD_LAZY);
    OSStatus (*Create)(CFAllocatorRef, int32_t, int32_t, uint32_t, CFDictionaryRef, CFDictionaryRef,
                       CFAllocatorRef, OutputCallback, void *, SessionRef *) = dlsym(vt, "VTCompressionSessionCreate");
    OSStatus (*Encode)(SessionRef, CVImageBufferRef, CMTime, CMTime, CFDictionaryRef, void *, uint32_t *) =
        dlsym(vt, "VTCompressionSessionEncodeFrame");
    OSStatus (*Complete)(SessionRef, CMTime) = dlsym(vt, "VTCompressionSessionCompleteFrames");
    OSStatus (*Set)(SessionRef, CFStringRef, CFTypeRef) = dlsym(vt, "VTSessionSetProperty");
    void (*Invalidate)(SessionRef) = dlsym(vt, "VTCompressionSessionInvalidate");

    SessionRef s = NULL;
    OSStatus st = Create(NULL, w, h, 'avc1', NULL, NULL, NULL, encoded, NULL, &s);
    if (st || !s)
        return fprintf(stderr, "compression session: %d\n", (int)st), 1;
    int gop = 300;
    Set(s, CFSTR("AllowFrameReordering"), kCFBooleanFalse);
    Set(s, CFSTR("AverageBitRate"), CFNumberCreate(NULL, kCFNumberIntType, &rate));
    Set(s, CFSTR("ExpectedFrameRate"), CFNumberCreate(NULL, kCFNumberIntType, &fps));
    Set(s, CFSTR("MaxKeyFrameInterval"), CFNumberCreate(NULL, kCFNumberIntType, &gop));
    st = Set(s, CFSTR("ProfileLevel"), (w > 320 * 2 ? CFSTR("H264_Baseline_3_1") : CFSTR("H264_Baseline_3_0")));
    printf("profile set: %d\n", (int)st);

    const void *k[] = { kCVPixelBufferIOSurfacePropertiesKey };
    const void *v[] = { CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks) };
    CFDictionaryRef attr = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CVPixelBufferRef pb = NULL;
    if (CVPixelBufferCreate(NULL, w, h, kCVPixelFormatType_32BGRA, attr, &pb))
        return fprintf(stderr, "pixel buffer failed\n"), 1;

    out = malloc(room);
    sample = malloc(room);
    uint32_t *fb = malloc((size_t)w * h * 4), *dst = malloc((size_t)w * h * 4);
    static uint32_t jus[64], zus[64];
    uint64_t jb = 0, zb = 0, total = 0, key = 0;
    int nj = 0, sent = 0;
    FILE *f = fopen(argv[1], "wb");
    uint32_t head[4] = { screen_hard ? 0x58485656 : 0x34485656, w, h, frames };
    fwrite(head, 4, 4, f);
    for (int i = 0; i < frames; i++) {
        screen(fb, w, w, h, i);
        CVPixelBufferLockBaseAddress(pb, 0);
        for (int y = 0; y < h; y++)
            memcpy((uint8_t *)CVPixelBufferGetBaseAddress(pb) + y * CVPixelBufferGetBytesPerRow(pb), fb + (size_t)y * w, w * 4);
        CVPixelBufferUnlockBaseAddress(pb, 0);
        out_len = 0;
        CMTime at = CMTimeMake(i * 5000 + 1, 100000), none = { 0 };
        st = Encode(s, pb, at, none, NULL, NULL, NULL);
        if (!st)
            st = Complete(s, none);
        if (st || !out_len)
            return fprintf(stderr, "encode %d: %d\n", i, (int)st), 1;
        uint32_t p[2] = { out_len, i == 0 };
        fwrite(p, 4, 2, f);
        fwrite(out, 1, out_len, f);
        total += out_len;
        if (!i)
            key = out_len;
        sent++;
        usleep(20000);
        if (i % 10 == 0 && nj < 64) {
            uint32_t b, z;
            tight(fb, w, h, dst, &jus[nj], &b, &z, &zus[nj]);
            jb += b;
            zb += z;
            nj++;
        }
    }
    fclose(f);
    Invalidate(s);
    printf("H.264: %d frames, key %.1f KB, mean %.1f KB/frame = %.2f Mbit/s at %d fps\n", sent, key / 1024.0,
           total / 1024.0 / sent, total * 8.0 * fps / sent / 1e6, fps);
    printf("same frames, whole screen: JPEG q75 %.1f KB, zlib %.1f KB\n", jb / 1024.0 / nj, zb / 1024.0 / nj);
    report("jpeg dec", jus, nj);
    report("inflate", zus, nj);
    return 0;
}
