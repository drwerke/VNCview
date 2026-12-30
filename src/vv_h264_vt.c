// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Hardware H.264 decoder of iOS 6: VideoToolbox, private until iOS 8, loaded with dlopen/dlsym (no link time
// dependency). It works outside the app sandbox (the Cydia install in /Applications); inside it no session can
// be created (error -12913 on iOS 6.1.3) and decode() answers VV_H264_UNAVAILABLE.
// Output is BGRA, the framebuffer's layout: draw() is a copy. 420v decodes faster (8 against 14 ms at 768x1024
// on an iPad 4), but reading its buffer and converting it on the CPU took 10 to 15 ms more, against 2 ms for
// the BGRA copy (docs/H264.md).

#include "vv_h264.h"

#if defined(__APPLE__) && defined(__arm__)

#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SPS 128
#define MAX_PPS 128

// The declarations of the public API of iOS 8, without the arguments that iOS 6 does not have.
typedef void *SessionRef;
typedef struct {
    void (*fn)(void *, void *, OSStatus, uint32_t, CVImageBufferRef, CMTime, CMTime);
    void *ref;
} Callback;

static struct {
    OSStatus (*Create)(CFAllocatorRef, CMVideoFormatDescriptionRef, CFDictionaryRef, CFDictionaryRef,
                       const Callback *, SessionRef *);
    OSStatus (*Decode)(SessionRef, CMSampleBufferRef, uint32_t, void *, uint32_t *);
    OSStatus (*Wait)(SessionRef);
    void (*Invalidate)(SessionRef);
} vt;

// Why the hardware decoder was last given up, for the information panel (see vv_h264.h). Written by the
// network thread, read by the UI: a plain int is enough for a number that is only shown.
static volatile int last_error;

static int load(void)
{
    static int state; // 0: not tried, 1: loaded, -1: not there
    if (state)
        return state > 0;
    void *lib = dlopen("/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox", RTLD_LAZY);
    if (!lib)
        lib = dlopen("/System/Library/PrivateFrameworks/VideoToolbox.framework/VideoToolbox", RTLD_LAZY);
    if (lib) {
        vt.Create = dlsym(lib, "VTDecompressionSessionCreate");
        vt.Decode = dlsym(lib, "VTDecompressionSessionDecodeFrame");
        vt.Wait = dlsym(lib, "VTDecompressionSessionWaitForAsynchronousFrames");
        vt.Invalidate = dlsym(lib, "VTDecompressionSessionInvalidate");
    }
    state = vt.Create && vt.Decode && vt.Wait && vt.Invalidate ? 1 : -1;
    if (state < 0)
        last_error = VV_H264_HW_NOT_LOADED;
    return state > 0;
}

typedef struct vt_dec {
    int w, h;
    SessionRef session;
    CMVideoFormatDescriptionRef format;
    uint8_t sps[MAX_SPS], pps[MAX_PPS];
    size_t sps_len, pps_len;
    uint8_t *avcc; // the slices with length prefixes instead of start codes
    size_t avcc_cap;
    CVImageBufferRef image; // last picture
    OSStatus status;
} vt_dec;

static void output(void *ref, void *frame, OSStatus status, uint32_t flags, CVImageBufferRef image, CMTime pts,
                   CMTime duration)
{
    vt_dec *d = ref;
    d->status = status;
    if (!status && image) {
        CVBufferRetain(image);
        if (d->image)
            CVBufferRelease(d->image);
        d->image = image;
    }
}

static void close_session(vt_dec *d)
{
    if (d->session) {
        vt.Wait(d->session);
        vt.Invalidate(d->session);
        CFRelease(d->session);
        d->session = NULL;
    }
    if (d->format) {
        CFRelease(d->format);
        d->format = NULL;
    }
}

static CFDictionaryRef dictionary(const void **keys, const void **values, CFIndex n)
{
    return CFDictionaryCreate(NULL, keys, values, n, &kCFTypeDictionaryKeyCallBacks,
                              &kCFTypeDictionaryValueCallBacks);
}

static int open_session(vt_dec *d)
{
    close_session(d);
    // AVC configuration record: one SPS, one PPS, 4 byte lengths
    uint8_t box[11 + MAX_SPS + MAX_PPS] = {1, d->sps[1], d->sps[2], d->sps[3], 0xff, 0xe1};
    size_t n = 6;
    box[n++] = (uint8_t)(d->sps_len >> 8);
    box[n++] = (uint8_t)d->sps_len;
    memcpy(box + n, d->sps, d->sps_len);
    n += d->sps_len;
    box[n++] = 1;
    box[n++] = (uint8_t)(d->pps_len >> 8);
    box[n++] = (uint8_t)d->pps_len;
    memcpy(box + n, d->pps, d->pps_len);
    n += d->pps_len;

    CFDataRef data = CFDataCreate(NULL, box, (CFIndex)n);
    const void *avcc_key = CFSTR("avcC"), *avcc_value = data;
    CFDictionaryRef atoms = dictionary(&avcc_key, &avcc_value, 1);
    const void *ext_key = CFSTR("SampleDescriptionExtensionAtoms"), *ext_value = atoms;
    CFDictionaryRef ext = dictionary(&ext_key, &ext_value, 1);
    OSStatus st = CMVideoFormatDescriptionCreate(NULL, 'avc1', d->w, d->h, ext, &d->format);
    CFRelease(ext);
    CFRelease(atoms);
    CFRelease(data);
    if (st || !d->format) {
        last_error = VV_H264_HW_FORMAT;
        return -1;
    }

    int pixels = kCVPixelFormatType_32BGRA;
    CFNumberRef number = CFNumberCreate(NULL, kCFNumberIntType, &pixels);
    CFDictionaryRef surface = dictionary(NULL, NULL, 0);
    const void *keys[] = {kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferIOSurfacePropertiesKey};
    const void *values[] = {number, surface};
    CFDictionaryRef attributes = dictionary(keys, values, 2);
    Callback callback = {output, d};
    st = vt.Create(NULL, d->format, NULL, attributes, &callback, &d->session);
    CFRelease(attributes);
    CFRelease(surface);
    CFRelease(number);
    if (st || !d->session) {
        d->session = NULL;
        last_error = st ? (int)st : VV_H264_HW_FORMAT;
    }
    return d->session ? 0 : -1;
}

static void *vt_create(void *unused, int w, int h)
{
    if (!load())
        return NULL;
    vt_dec *d = calloc(1, sizeof(*d));
    if (d) {
        d->w = w;
        d->h = h;
    }
    return d;
}

static void vt_destroy(void *dec)
{
    vt_dec *d = dec;
    close_session(d);
    if (d->image)
        CVBufferRelease(d->image);
    free(d->avcc);
    free(d);
}

// The next NAL unit of an Annex B buffer.
static const uint8_t *next_nal(const uint8_t **p, const uint8_t *end, size_t *len)
{
    const uint8_t *a = *p;
    while (end - a >= 3 && !(a[0] == 0 && a[1] == 0 && a[2] == 1))
        a++;
    if (end - a < 3)
        return NULL;
    a += 3;
    const uint8_t *b = a;
    while (end - b >= 3 && !(b[0] == 0 && b[1] == 0 && (b[2] == 1 || (b[2] == 0 && end - b >= 4 && b[3] == 1))))
        b++;
    if (end - b < 3)
        b = end;
    *len = (size_t)(b - a);
    *p = b;
    return a;
}

static int vt_decode(void *dec, const uint8_t *data, size_t len)
{
    vt_dec *d = dec;
    // A start code of 3 bytes becomes a length of 4: at most 4/3 of the data.
    size_t need = len + len / 3 + 4;
    if (need > d->avcc_cap) {
        uint8_t *p = realloc(d->avcc, need);
        if (!p)
            return VV_H264_ERROR;
        d->avcc = p;
        d->avcc_cap = need;
    }
    const uint8_t *p = data, *end = data + len, *u;
    size_t n, at = 0;
    int changed = 0;
    while ((u = next_nal(&p, end, &n))) {
        if (!n)
            continue;
        int type = u[0] & 31;
        if (type == 7) {
            if (n < 4 || n > MAX_SPS) {
                last_error = VV_H264_HW_PARAMETERS;
                return VV_H264_UNAVAILABLE;
            }
            if (n != d->sps_len || memcmp(d->sps, u, n)) {
                memcpy(d->sps, u, n);
                d->sps_len = n;
                changed = 1;
            }
        } else if (type == 8) {
            if (n > MAX_PPS) {
                last_error = VV_H264_HW_PARAMETERS;
                return VV_H264_UNAVAILABLE;
            }
            if (n != d->pps_len || memcmp(d->pps, u, n)) {
                memcpy(d->pps, u, n);
                d->pps_len = n;
                changed = 1;
            }
        } else if (type != 9) { // not the access unit delimiter
            d->avcc[at++] = (uint8_t)(n >> 24);
            d->avcc[at++] = (uint8_t)(n >> 16);
            d->avcc[at++] = (uint8_t)(n >> 8);
            d->avcc[at++] = (uint8_t)n;
            memcpy(d->avcc + at, u, n);
            at += n;
        }
    }
    if (d->sps_len && d->pps_len && (changed || !d->session) && open_session(d))
        return VV_H264_UNAVAILABLE;
    if (!at)
        return VV_H264_NO_PICTURE;
    if (!d->session)
        return VV_H264_ERROR;

    if (d->image) {
        CVBufferRelease(d->image);
        d->image = NULL;
    }
    d->status = 0;
    CMBlockBufferRef block = NULL;
    CMSampleBufferRef sample = NULL;
    OSStatus st = CMBlockBufferCreateWithMemoryBlock(NULL, d->avcc, at, kCFAllocatorNull, NULL, 0, at, 0, &block);
    if (!st)
        st = CMSampleBufferCreate(NULL, block, true, NULL, NULL, d->format, 1, 0, NULL, 1, &at, &sample);
    if (!st) {
        uint32_t info = 0;
        st = vt.Decode(d->session, sample, 0, NULL, &info); // flags 0: synchronous
        vt.Wait(d->session);
    }
    if (sample)
        CFRelease(sample);
    if (block)
        CFRelease(block);
    if (!st && !d->status && d->image)
        return VV_H264_PICTURE;
    last_error = st ? (int)st : d->status ? (int)d->status : VV_H264_HW_NO_PICTURE;
    return VV_H264_ERROR;
}

static int vt_draw(void *dec, uint32_t *dst, int stride, int w, int h)
{
    vt_dec *d = dec;
    CVImageBufferRef img = d->image;
    if (!img || CVPixelBufferGetPixelFormatType(img) != kCVPixelFormatType_32BGRA ||
        CVPixelBufferGetWidth(img) < (size_t)w || CVPixelBufferGetHeight(img) < (size_t)h ||
        // a stream that declares a picture much larger than its rectangle is refused, as the software decoder does
        // (the hardware decoder itself stops at its level limit, 1920x1088 on these devices)
        CVPixelBufferGetWidth(img) > (size_t)w + 64 || CVPixelBufferGetHeight(img) > (size_t)h + 64 ||
        CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly)) {
        last_error = VV_H264_HW_PICTURE;
        return -1;
    }
    const uint8_t *from = CVPixelBufferGetBaseAddress(img);
    size_t row = CVPixelBufferGetBytesPerRow(img);
    for (int j = 0; j < h; j++) // memcpy: this memory is slow to read in small pieces
        memcpy(dst + (size_t)j * stride, from + (size_t)j * row, (size_t)w * 4);
    CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
    return 0;
}

static int vt_hardware(void *dec) { return 1; }

const vv_h264_decoder *vv_h264_hardware(void)
{
    static const vv_h264_decoder api = {vt_create, vt_decode, vt_draw, vt_hardware, vt_destroy};
    return load() ? &api : NULL;
}

int vv_h264_hardware_error(void) { return last_error; }

#else

const vv_h264_decoder *vv_h264_hardware(void) { return NULL; }
int vv_h264_hardware_error(void) { return VV_H264_HW_NOT_LOADED; }

#endif
