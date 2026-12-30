// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVSession.h"
#import <ImageIO/ImageIO.h>
#include "vv_h264.h"

#define VV_CONNECT_TIMEOUT 15
// Redraws happen at the end of each server frame. An update slower than this is shown as it arrives.
#define VV_PARTIAL_DELAY (NSEC_PER_SEC / 15)

@interface VVSession ()
- (void)netResize:(CGSize)size;
- (void)netUpdate:(CGRect)rect;
- (void)netFrameDone;
- (void)netBell;
- (void)netCutText:(NSString *)text;
@end

static void cbResize(void *ctx, int w, int h)
{
    @autoreleasepool { [(__bridge VVSession *)ctx netResize:CGSizeMake(w, h)]; }
}

static void cbUpdate(void *ctx, int x, int y, int w, int h)
{
    @autoreleasepool { [(__bridge VVSession *)ctx netUpdate:CGRectMake(x, y, w, h)]; }
}

static void cbFrameDone(void *ctx)
{
    @autoreleasepool { [(__bridge VVSession *)ctx netFrameDone]; }
}

static void cbBell(void *ctx)
{
    @autoreleasepool { [(__bridge VVSession *)ctx netBell]; }
}

static void cbCutText(void *ctx, const char *latin1, size_t len)
{
    @autoreleasepool {
        NSString *s = [[NSString alloc] initWithBytes:latin1 length:len encoding:NSISOLatin1StringEncoding];
        if (s) [(__bridge VVSession *)ctx netCutText:s];
    }
}

// Runs on the network thread.
static int cbDecodeJPEG(void *ctx, const uint8_t *data, size_t len, uint32_t *dst, int dstStride, int w, int h)
{
    @autoreleasepool {
        int result = -1;
        CFDataRef cf = CFDataCreateWithBytesNoCopy(NULL, data, (CFIndex)len, kCFAllocatorNull);
        CGImageSourceRef src = cf ? CGImageSourceCreateWithData(cf, NULL) : NULL;
        NSDictionary *opts = @{ (__bridge id)kCGImageSourceShouldCache: @NO };
        CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, (__bridge CFDictionaryRef)opts) : NULL;
        if (img && CGImageGetWidth(img) == (size_t)w && CGImageGetHeight(img) == (size_t)h) {
            CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
            CGContextRef c = CGBitmapContextCreate(dst, w, h, 8, (size_t)dstStride * 4, rgb,
                                                   kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaNoneSkipFirst);
            if (c) {
                CGContextSetBlendMode(c, kCGBlendModeCopy);
                CGContextDrawImage(c, CGRectMake(0, 0, w, h), img);
                CGContextRelease(c);
                result = 0;
            }
            CGColorSpaceRelease(rgb);
        }
        if (img) CGImageRelease(img);
        if (src) CFRelease(src);
        if (cf) CFRelease(cf);
        return result;
    }
}

@implementation VVSession {
    NSString *_host;
    int _port;
    NSString *_password;
    vv_options _options;
    vv_h264_chain _h264;                // decoders of this connection, used by the network thread
    vv_client *_client;                 // created and freed on the main thread
    dispatch_semaphore_t _finished;
    BOOL _threadStarted;
    volatile BOOL _stopped;

    // guarded by @synchronized(self)
    CGRect _dirty;
    BOOL _flushPending;                 // a flush is queued for the end of a frame
    BOOL _partialPending;               // the timer for a slow frame is running
    BOOL _bellPending;
}

- (id)initWithHost:(NSString *)host port:(int)port password:(NSString *)password options:(vv_options)options
{
    if ((self = [super init])) {
        _host = [host copy];
        _port = port;
        _password = [password copy];
        _options = options;
        _dirty = CGRectNull;
    }
    return self;
}

- (void)dealloc
{
    if (_client) vv_client_free(_client);
}

- (void)start
{
    if (_threadStarted || _stopped) return;
    vv_callbacks cb = {
        .ctx = (__bridge void *)self,
        .resize = cbResize,
        .update = cbUpdate,
        .frame_done = cbFrameDone,
        .bell = cbBell,
        .cut_text = cbCutText,
        .decode_jpeg = cbDecodeJPEG,
    };
    // Hardware while it can be had (not in the app sandbox), otherwise software.
    _h264.preferred = vv_h264_hardware();
    _h264.fallback = vv_h264_software();
    if (_h264.fallback) {
        cb.h264 = &vv_h264_chain_decoder;
        cb.h264_ctx = &_h264;
    }
    _client = vv_client_new(&cb, &_options);
    if (!_client) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!_stopped) [self.delegate session:self didFailWithError:VV_ERR_MEMORY message:nil];
        });
        return;
    }
    _threadStarted = YES;
    _finished = dispatch_semaphore_create(0);
    NSThread *t = [[NSThread alloc] initWithTarget:self selector:@selector(networkMain) object:nil];
    t.name = @"vnc";
    t.stackSize = 1024 * 1024;
    [t start];
}

- (void)networkMain
{
    @autoreleasepool {
        vv_client *c = _client;     // stays valid until _finished is signalled
        BOOL ok = !_stopped
            && vv_client_connect(c, [_host UTF8String], _port, VV_CONNECT_TIMEOUT) == 0
            && !_stopped
            && vv_client_handshake(c, [_password length] ? [_password UTF8String] : NULL) == 0;
        if (ok) {
            const char *n = vv_client_desktop_name(c);
            NSString *name = [NSString stringWithUTF8String:n]
                ?: [NSString stringWithCString:n encoding:NSISOLatin1StringEncoding];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (_stopped) return;
                _desktopName = [name copy];
                _connected = YES;
                [self.delegate sessionDidConnect:self];
            });
            vv_client_run(c);
        }
        vv_err err = vv_client_errcode(c);
        NSString *message = [NSString stringWithUTF8String:vv_client_error(c) ?: ""];
        dispatch_semaphore_signal(_finished);
        dispatch_async(dispatch_get_main_queue(), ^{
            _connected = NO;
            // The client is kept until stop or dealloc, so the last frame stays on screen.
            if (!_stopped && err != VV_ERR_STOPPED)
                [self.delegate session:self didFailWithError:err message:message];
            if (_stopped) [self freeClient];
        });
    }
}

// Main thread, only once the network thread is done with the client.
- (void)freeClient
{
    if (_client) {
        vv_client_free(_client);
        _client = NULL;
    }
}

- (void)stop
{
    if (_stopped) return;
    _stopped = YES;
    _connected = NO;
    self.delegate = nil;
    if (!_client) return;
    vv_client_stop(_client);
    // Still running: the completion block of networkMain frees it. Already finished: free now.
    if (!_threadStarted || dispatch_semaphore_wait(_finished, DISPATCH_TIME_NOW) == 0) {
        if (_threadStarted) dispatch_semaphore_signal(_finished);
        [self freeClient];
    }
}

- (void)stopAndWait
{
    [self stop];
    if (!_client || !_threadStarted) return;
    if (dispatch_semaphore_wait(_finished, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) == 0) {
        dispatch_semaphore_signal(_finished);
        [self freeClient];
    }
}

#pragma mark - network thread

- (void)netResize:(CGSize)size
{
    @synchronized (self) { _dirty = CGRectNull; }
    dispatch_async(dispatch_get_main_queue(), ^{
        if (_stopped) return;
        _framebufferSize = size;
        [self.delegate session:self didResize:size];
    });
}

// Accumulate a dirty union, flushed by netFrameDone, or by a timer while a long frame is coming in.
- (void)netUpdate:(CGRect)rect
{
    @synchronized (self) {
        _dirty = CGRectUnion(_dirty, rect);
        if (_partialPending) return;
        _partialPending = YES;
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, VV_PARTIAL_DELAY), dispatch_get_main_queue(), ^{
        @synchronized (self) { _partialPending = NO; }
        [self flushDirty];
    });
}

// At most one of these blocks is queued on the main thread at any time.
- (void)netFrameDone
{
    @synchronized (self) {
        if (_flushPending || CGRectIsNull(_dirty)) return;
        _flushPending = YES;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        @synchronized (self) { _flushPending = NO; }
        [self flushDirty];
    });
}

// Main thread.
- (void)flushDirty
{
    CGRect r;
    @synchronized (self) {
        r = _dirty;
        _dirty = CGRectNull;
    }
    if (!_stopped && !CGRectIsNull(r)) [self.delegate session:self didUpdateRect:r];
}

- (void)netBell
{
    @synchronized (self) {
        if (_bellPending) return;
        _bellPending = YES;
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 4), dispatch_get_main_queue(), ^{
        @synchronized (self) { _bellPending = NO; }
        if (!_stopped) [self.delegate sessionDidRingBell:self];
    });
}

- (void)netCutText:(NSString *)text
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!_stopped) [self.delegate session:self didReceiveCutText:text];
    });
}

#pragma mark - main thread

- (void)pointerAt:(CGPoint)p buttons:(int)buttons
{
    if (_connected && _client) vv_client_pointer(_client, (int)p.x, (int)p.y, buttons);
}

- (void)key:(uint32_t)keysym down:(BOOL)down
{
    if (_connected && _client && keysym) vv_client_key(_client, keysym, down ? 1 : 0);
}

- (void)sendCutText:(NSString *)text
{
    if (!_connected || !_client) return;
    NSString *unix_ = [text stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"];
    NSData *d = [unix_ dataUsingEncoding:NSISOLatin1StringEncoding allowLossyConversion:YES];
    if ([d length]) vv_client_cut_text(_client, [d bytes], MIN([d length], (NSUInteger)(1024 * 1024)));
}

- (BOOL)getStats:(vv_stats *)stats
{
    if (!_client) return NO;
    vv_client_get_stats(_client, stats);
    return YES;
}

- (void)readFramebuffer:(void (^)(const uint32_t *, int, int))block
{
    if (!_client) return;
    vv_client_lock(_client);
    int w = 0, h = 0;
    const uint32_t *fb = vv_client_fb(_client, &w, &h);
    if (fb && w > 0 && h > 0) block(fb, w, h);
    vv_client_unlock(_client);
}

@end
