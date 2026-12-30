// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Private to src/ (and tests): client state, buffered network input, decoder helpers.

#ifndef VV_INTERNAL_H
#define VV_INTERNAL_H

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>

#include "vv_rfb.h"

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "VNCview's core assumes a little endian host"
#endif

#define VV_MAX_DIM 4096
#define VV_BUF_SIZE 65536           // network input and inflate output buffers
#define VV_MAX_CUT (1u << 20)       // clipboard bytes delivered / sent
#define VV_MAX_CUT_SKIP (16u << 20) // longer than this is not a clipboard, it is garbage
#define VV_MAX_OUT (4u << 20)       // pending output
#define VV_SLOT_US 100000           // statistics: frames and bytes are counted in 100 ms slots
#define VV_RATE_SLOTS 16            // more than the 10 of one second
#define VV_PROBES 8                 // our fences not answered yet that are remembered
#define VV_RTT_KEEP 16              // more than the samples of 10 s
#define VV_H264_MAX_BYTES (4u << 20) // one H.264 rectangle
#define VV_H264_CONTEXTS 4           // decoders kept, one per rectangle
#define VV_H264_MAX_ERRORS 3         // broken streams before H.264 is withdrawn

// Bytes [r, w) of p are unread.
typedef struct vv_buf {
    uint8_t *p;
    size_t r, w;
} vv_buf;

// Inflated view of the next comp_left compressed bytes of the connection (z == NULL: out already
// holds the data).
typedef struct vv_zr {
    z_stream *z;
    size_t comp_left;
    vv_buf out;
} vv_zr;

typedef struct vv_zstream {
    z_stream z;
    int ready;
} vv_zstream;

typedef struct vv_h264_context {
    void *dec; // NULL: free
    int x, y, w, h;
    uint32_t used;
} vv_h264_context;

typedef struct vv_rate {
    uint64_t slot; // time / VV_SLOT_US
    uint64_t bytes;
    uint32_t frames;
} vv_rate;

struct vv_client {
    vv_callbacks cb;
    vv_options opt;

    int fd;
    int wake[2]; // self-pipe: [0] read, [1] write
    int stop;    // atomic

    vv_err err;
    char errmsg[512];
    char *name;

    pthread_mutex_t fb_lock;
    uint32_t *fb;
    int width, height; // written by the network thread only

    // out_lock protects everything from here to bytes_in.
    pthread_mutex_t out_lock;
    uint8_t *out;
    size_t out_len, out_cap;
    int out_error;  // errno of a failed send
    int ready;      // handshake done: input messages may be sent
    int in_w, in_h; // copy of width/height for the sender threads
    uint64_t bytes_in;
    vv_stats stats; // bytes_in, rates and rtt_min_us are filled in by vv_client_get_stats
    vv_rate rate[VV_RATE_SLOTS];
    int peer_fence;      // the server speaks Fence
    uint32_t probe_seq;  // number of the next fence of ours
    uint64_t probe_at;   // when the last one left (0: none yet)
    struct { uint32_t seq; uint64_t at; } probe[VV_PROBES]; // at == 0: free
    struct { uint64_t at; uint32_t us; } rtt[VV_RTT_KEEP];

    // Network thread only.
    int continuous;   // ContinuousUpdates enabled
    uint64_t wait_us; // total time spent waiting for input

    vv_buf in;
    uint8_t *cbuf;   // compressed input chunk
    uint8_t *zout;   // inflate output
    uint8_t *tmp;    // grow-only scratch (JPEG, cut text)
    size_t tmp_cap;
    vv_zstream zlib_stream, zrle_stream, tight_stream[4];

    // H.264, network thread only (vv_dec_h264.c).
    vv_h264_context h264_ctx[VV_H264_CONTEXTS];
    uint32_t h264_clock;
    int h264_on;          // the last SetEncodings offered it
    int h264_offered;     // some SetEncodings did, so rectangles of it may arrive
    int h264_disabled;    // withdrawn after errors
    int h264_errors, h264_good, h264_skipped;
    int h264_refresh;     // ask for the whole screen at the end of this update
    int h264_renegotiate; // send SetEncodings again

    // Test hook: when n_encodings > 0 SetEncodings sends this list instead of the built-in one.
    const int32_t *test_encodings;
    int n_encodings;
    // Test hook (vvbench): 1 = ask for the next update only after the whole previous one.
    int lockstep;
};

static inline uint32_t vv_be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }

static inline uint32_t vv_be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

// A 32-bit PIXEL in the negotiated format (B,G,R,x in memory).
static inline uint32_t vv_pixel(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v & 0x00ffffffu;
}

// ---- vv_net.c ----
uint64_t vv_now_us(void); // for measuring intervals

// The slot of the current time, for adding to its counters. out_lock held.
static inline vv_rate *vv_rate_now(vv_client *c)
{
    uint64_t slot = vv_now_us() / VV_SLOT_US;
    vv_rate *r = &c->rate[slot % VV_RATE_SLOTS];
    if (r->slot != slot) {
        r->slot = slot;
        r->bytes = 0;
        r->frames = 0;
    }
    return r;
}
int vv_fail(vv_client *c, vv_err code, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int vv_stopped(vv_client *c);
// Makes at least n (<= VV_BUF_SIZE) contiguous bytes available at c->in.p + c->in.r.
int vv_need(vv_client *c, size_t n);
// Returns a pointer to the next n bytes and consumes them; NULL on failure. Valid until the next read.
const uint8_t *vv_get(vv_client *c, size_t n);
int vv_read(vv_client *c, void *dst, size_t n);
int vv_skip(vv_client *c, size_t n);
int vv_read_u32(vv_client *c, uint32_t *v);
// Queues a whole message and sends as much as possible without blocking. if_ready: drop it unless
// the handshake is complete. Thread safe.
void vv_send(vv_client *c, const void *head, size_t head_len, const void *body, size_t body_len, int if_ready);
uint8_t *vv_scratch(vv_client *c, size_t n);

// ---- vv_zr.c ----
int vv_zr_open(vv_client *c, vv_zr *zr, vv_zstream *s, size_t comp_len);
// Makes at least n (<= VV_BUF_SIZE) inflated bytes available at zr->out.p + zr->out.r.
int vv_zr_need(vv_client *c, vv_zr *zr, size_t n);
// Consumes the rest of the compressed data; fails if it holds more than what was read.
int vv_zr_finish(vv_client *c, vv_zr *zr);

static inline const uint8_t *vv_zr_get(vv_client *c, vv_zr *zr, size_t n)
{
    if (zr->out.w - zr->out.r < n && vv_zr_need(c, zr, n))
        return NULL;
    const uint8_t *p = zr->out.p + zr->out.r;
    zr->out.r += n;
    return p;
}

// Compressed length of n uncompressed bytes can never exceed this.
static inline uint64_t vv_zbound(uint64_t n) { return n + (n >> 8) + 1024; }

// ---- decoders: the rectangle has already been checked to be inside the framebuffer ----
int vv_dec_raw(vv_client *c, int x, int y, int w, int h);
int vv_dec_copyrect(vv_client *c, int x, int y, int w, int h);
int vv_dec_rre(vv_client *c, int x, int y, int w, int h);
int vv_dec_hextile(vv_client *c, int x, int y, int w, int h);
int vv_dec_zlib(vv_client *c, int x, int y, int w, int h);
int vv_dec_tight(vv_client *c, int x, int y, int w, int h);
int vv_dec_zrle(vv_client *c, int x, int y, int w, int h);

// Drops every H.264 decoder.
void vv_h264_reset(vv_client *c);
// Decides whether H.264 is offered at the present screen size. Returns 1 if that changed.
int vv_h264_update(vv_client *c);
// Returns 1 if the rectangle was drawn, 0 if not, -1 on failure.
int vv_dec_h264(vv_client *c, int x, int y, int w, int h);

// Fill a rectangle of the framebuffer (lock held by the caller).
static inline void vv_fill(vv_client *c, int x, int y, int w, int h, uint32_t pix)
{
    uint32_t *row = c->fb + (size_t)y * c->width + x;
    for (int j = 0; j < h; j++, row += c->width)
        for (int i = 0; i < w; i++)
            row[i] = pix;
}

#endif
