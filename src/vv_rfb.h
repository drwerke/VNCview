// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// RFB (VNC) client core in portable C99. No UIKit, no Objective-C: it builds and is tested on the
// host (Linux, gcc) and on iOS 6 (armv7/armv7s). This header is the contract between the core
// (src/) and the app (app/). Do not change it without updating both sides.
//
// Threading model
//   - One network thread calls vv_client_connect(), vv_client_handshake() and then vv_client_run(),
//     which blocks until the connection ends or vv_client_stop() is called.
//   - Any other thread (the UI) may call vv_client_stop(), vv_client_pointer(), vv_client_key(),
//     vv_client_cut_text(), vv_client_request_full() and vv_client_lock()/unlock() at any time.
//   - Callbacks are invoked on the network thread. The UI must hop to its own thread itself.
//   - The framebuffer is written only on the network thread while it holds the framebuffer lock.
//     A reader takes vv_client_lock(), reads vv_client_fb(), then vv_client_unlock(). Keep it short.
//
// Framebuffer format
//   uint32_t per pixel, value 0x00RRGGBB in host byte order (little endian on ARM and x86: bytes in
//   memory B,G,R,0). The unused top byte is to be ignored: the hardware H.264 decoder leaves 0xff there. On iOS: CGImage with kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst.
//   Stride is exactly width pixels. The client always sends SetPixelFormat for 32 bpp, depth 24,
//   little endian, true colour, max 255, shifts R=16 G=8 B=0, so servers send that format.

#ifndef VV_RFB_H
#define VV_RFB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct vv_client vv_client;

// Buttons mask for vv_client_pointer (RFB PointerEvent bits).
enum {
    VV_BTN_LEFT = 1 << 0,
    VV_BTN_MIDDLE = 1 << 1,
    VV_BTN_RIGHT = 1 << 2,
    VV_BTN_WHEEL_UP = 1 << 3,
    VV_BTN_WHEEL_DOWN = 1 << 4,
    VV_BTN_WHEEL_LEFT = 1 << 5,
    VV_BTN_WHEEL_RIGHT = 1 << 6
};

// ---- H.264 (encoding 50, "Open H.264") ----
// The core reads the rectangles and keeps one decoder per rectangle; the decoding itself is given to it
// (vv_h264.h has the software and hardware ones). All calls come from the network thread.
#define VV_H264_PADDING 64 // readable zero bytes after the data passed to decode()

// Results of decode().
enum {
    VV_H264_PICTURE = 0,     // a picture is ready for draw()
    VV_H264_NO_PICTURE = 1,  // nothing to show yet (e.g. parameter sets only)
    VV_H264_ERROR = -1,      // broken data or decoder failure: the core drops this decoder
    VV_H264_UNAVAILABLE = -2 // this decoder cannot be used here (treated as an error by the core)
};

typedef struct vv_h264_decoder {
    // A decoder for a w x h rectangle; NULL on failure. ctx is vv_callbacks.h264_ctx.
    void *(*create)(void *ctx, int w, int h);
    // One rectangle's Annex B data. Called without the framebuffer lock.
    int (*decode)(void *dec, const uint8_t *data, size_t len);
    // Writes the last picture's top left w x h as 0x00RRGGBB (stride in pixels). Called with the
    // framebuffer lock held. Returns 0, or -1 without writing if it cannot (picture too small).
    int (*draw)(void *dec, uint32_t *dst, int dst_stride, int w, int h);
    // 1 if this decoder is the hardware one. May be NULL (software).
    int (*hardware)(void *dec);
    void (*destroy)(void *dec);
} vv_h264_decoder;

typedef struct vv_callbacks {
    void *ctx;
    // The framebuffer was (re)allocated to w x h (first ServerInit, or DesktopSize/ExtendedDesktopSize).
    // Called with the framebuffer lock NOT held. Contents are black until updates arrive.
    void (*resize)(void *ctx, int w, int h);
    // The rectangle changed. Called after the rectangle is fully written, lock NOT held.
    // The core may coalesce: one call per FramebufferUpdate with the bounding box is acceptable,
    // but per-rectangle calls are preferred (less redraw on slow devices).
    void (*update)(void *ctx, int x, int y, int w, int h);
    // End of one FramebufferUpdate message (good moment to flush redraws). May be NULL.
    void (*frame_done)(void *ctx);
    // Bell message. May be NULL.
    void (*bell)(void *ctx);
    // ServerCutText, Latin-1 bytes (not NUL terminated). May be NULL.
    void (*cut_text)(void *ctx, const char *latin1, size_t len);
    // Optional JPEG decoder for Tight JPEG rectangles. Decode data[0..len) into dst (0x00RRGGBB, stride
    // dst_stride pixels), exactly w x h. Return 0 on success, -1 on failure (connection is then closed).
    // If NULL the client does not advertise JPEG quality levels (Tight stays lossless).
    int (*decode_jpeg)(void *ctx, const uint8_t *data, size_t len, uint32_t *dst, int dst_stride, int w, int h);
    // Optional H.264 decoder (see above) and its context. NULL: encoding 50 is never offered.
    const vv_h264_decoder *h264;
    void *h264_ctx;
} vv_callbacks;

typedef struct vv_options {
    int shared;         // 1: ClientInit shared flag (leave other viewers connected). Default 1.
    int view_only;      // 1: pointer/key/cut-text calls are ignored. Default 0.
    int jpeg_quality;   // 0..9 Tight JPEG quality pseudo-encoding, -1 = lossless only. Default 6.
    int compress_level; // 0..9 Tight/ZRLE compression pseudo-encoding. Default 6.
    int flow_control;   // 1: offer Fence (-312) and ContinuousUpdates (-313). Default 1 (with iVNC 0.1.3 "auto" it is
                        // faster than pipelining; with iVNC 0.1.2 slower on high-latency links). 0: pipelined requests.
    int h264_max_pixels; // offer H.264 (encoding 50) for screens up to this many pixels, if a decoder is set.
                         // Default 0: never.
    // Preferred encoding order is fixed by the core: H.264 if offered, then Tight, ZRLE, Hextile, Zlib, RRE, CopyRect, Raw,
    // plus pseudo-encodings DesktopSize (-223), ExtendedDesktopSize (-308), LastRect (-224),
    // Fence (-312) and ContinuousUpdates (-313) if flow_control, and the quality/compress levels above.
} vv_options;

void vv_options_default(vv_options *o);

// Errors: functions returning int return 0 on success and -1 on failure; vv_client_error() then gives
// an English message (the app shows it, possibly translated by its own table keyed on vv_client_errcode).
typedef enum vv_err {
    VV_OK = 0,
    VV_ERR_RESOLVE,      // host name not found
    VV_ERR_CONNECT,      // TCP connect failed or timed out
    VV_ERR_PROTOCOL,     // bad data from the server / unsupported version
    VV_ERR_NO_SECURITY,  // no security type we support (we support None=1 and VNC Authentication=2)
    VV_ERR_AUTH_FAILED,  // server rejected the password (reason string in vv_client_error)
    VV_ERR_NEED_PASSWORD,// server wants VNC Authentication and password was NULL or empty
    VV_ERR_CLOSED,       // server closed the connection
    VV_ERR_IO,           // read/write error
    VV_ERR_MEMORY,       // allocation failed (framebuffer too large: limit 4096x4096)
    VV_ERR_STOPPED       // vv_client_stop() was called
} vv_err;

vv_client *vv_client_new(const vv_callbacks *cb, const vv_options *opt);
// Closes the socket and frees everything. Must not race with vv_client_run (join the thread first).
void vv_client_free(vv_client *c);

// Blocking TCP connect (IPv4 and IPv6 via getaddrinfo), timeout in seconds for the connect phase.
// Sets TCP_NODELAY and SO_NOSIGPIPE where available.
int vv_client_connect(vv_client *c, const char *host, int port, int timeout_s);
// ProtocolVersion (3.3, 3.7, 3.8; also 3.889 from Apple treated as 3.8), security, ClientInit,
// ServerInit, SetPixelFormat, SetEncodings, first full FramebufferUpdateRequest.
// password may be NULL. Only the first 8 bytes are used (VNC Authentication, DES).
int vv_client_handshake(vv_client *c, const char *password);
// Main loop: reads server messages and decodes. With a server that supports ContinuousUpdates they
// are enabled and updates arrive without being asked for; otherwise the next incremental
// FramebufferUpdateRequest is sent as soon as an update starts to arrive. Fences are answered. With a server that speaks Fence the
// client also sends its own, at most one per second and only with an update or an input message. Returns -1 with errcode VV_ERR_STOPPED when stopped, other codes on failure.
int vv_client_run(vv_client *c);
// Thread safe, async-signal-unsafe. Wakes vv_client_run (self-pipe) and makes it return.
void vv_client_stop(vv_client *c);

vv_err vv_client_errcode(const vv_client *c);
const char *vv_client_error(const vv_client *c);

// Valid after a successful handshake (UTF-8 best effort, never NULL).
const char *vv_client_desktop_name(const vv_client *c);

// Framebuffer access (see threading model).
void vv_client_lock(vv_client *c);
void vv_client_unlock(vv_client *c);
// Returns NULL before ServerInit. *w and *h receive the size.
const uint32_t *vv_client_fb(vv_client *c, int *w, int *h);

// Input, thread safe. Coordinates are framebuffer pixels, clamped by the core.
void vv_client_pointer(vv_client *c, int x, int y, int buttons);
void vv_client_key(vv_client *c, uint32_t keysym, int down);
void vv_client_cut_text(vv_client *c, const char *latin1, size_t len);
// Ask for a non-incremental update of the whole screen (e.g. after returning from background).
void vv_client_request_full(vv_client *c);

// Statistics for the info panel (bytes received since connect, rectangles by encoding).
uint64_t vv_client_bytes_in(const vv_client *c);

typedef struct vv_stats {
    uint64_t frames;   // FramebufferUpdate messages completely decoded
    uint64_t bytes_in; // as vv_client_bytes_in
    uint64_t busy_us;  // time spent in those updates not waiting for the network (decoding)
    uint64_t wait_us;  // time spent in those updates waiting for the rest of their data
    uint32_t fences;   // server fences answered
    int continuous;    // 1: ContinuousUpdates are enabled
    int fence;         // 1: the server speaks Fence, so the round trip is measured
    // Frames and bytes of the last whole second (ten 100 ms slots, the running one excluded).
    float fps;         // FramebufferUpdates completed per second
    float kbps;        // KiB received per second
    // Round trip measured with our own fences (see "Round trip" in vv_rfb.c): network both ways,
    // plus what the server had queued before the answer and the client's time to get through it.
    // Meaningful only if rtt_samples > 0; without Fence there is no estimate (rtt_samples stays 0).
    uint32_t rtt_samples; // answers received since connect
    uint32_t rtt_us;      // last one
    uint32_t rtt_min_us;  // lowest of the last 10 s (the last one if none is that recent)
    uint32_t rtt_avg_us;  // smoothed (1/8 of every new sample)
    int h264;             // VV_H264_OFF ... VV_H264_HARDWARE
    uint32_t h264_frames; // H.264 pictures drawn
    float h264_ms;        // decode and draw time of one, smoothed (1/8 of every new one)
} vv_stats;

enum {
    VV_H264_OFF,      // not offered (option, no decoder, screen too large, or withdrawn after errors)
    VV_H264_OFFERED,  // offered, no picture yet
    VV_H264_SOFTWARE, // the last picture came from the software decoder
    VV_H264_HARDWARE  // ... from the hardware decoder
};
// Thread safe.
void vv_client_get_stats(const vv_client *c, vv_stats *s);

// ---- keysyms (src/vv_keysym.c) ----
// Unicode code point to X11 keysym (Latin-1 identity, other BMP characters 0x01000000 | cp,
// '\n' -> XK_Return, '\b' -> XK_BackSpace, '\t' -> XK_Tab). Returns 0 if not representable.
uint32_t vv_keysym_from_unicode(uint32_t cp);

#define VV_XK_BackSpace 0xff08
#define VV_XK_Tab       0xff09
#define VV_XK_Return    0xff0d
#define VV_XK_Escape    0xff1b
#define VV_XK_Delete    0xffff
#define VV_XK_Home      0xff50
#define VV_XK_Left      0xff51
#define VV_XK_Up        0xff52
#define VV_XK_Right     0xff53
#define VV_XK_Down      0xff54
#define VV_XK_Page_Up   0xff55
#define VV_XK_Page_Down 0xff56
#define VV_XK_End       0xff57
#define VV_XK_Insert    0xff63
#define VV_XK_F1        0xffbe   // F1..F12 consecutive
#define VV_XK_Shift_L   0xffe1
#define VV_XK_Control_L 0xffe3
#define VV_XK_Meta_L    0xffe7
#define VV_XK_Alt_L     0xffe9
#define VV_XK_Super_L   0xffeb

#ifdef __cplusplus
}
#endif
#endif
