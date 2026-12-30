// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// RFB protocol: handshake, server messages, input messages, public API. See vv_rfb.h.

#include "vv_internal.h"
#include "vv_des.h"

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

#define MAX_NAME 65536
#define MAX_REASON 400

enum {
    ENC_RAW = 0,
    ENC_COPYRECT = 1,
    ENC_RRE = 2,
    ENC_HEXTILE = 5,
    ENC_ZLIB = 6,
    ENC_TIGHT = 7,
    ENC_ZRLE = 16,
    ENC_H264 = 50,
    ENC_QUALITY_0 = -32,
    ENC_DESKTOP_SIZE = -223,
    ENC_LAST_RECT = -224,
    ENC_COMPRESS_0 = -256,
    ENC_EXT_DESKTOP_SIZE = -308,
    ENC_FENCE = -312,
    ENC_CONTINUOUS = -313
};

enum {
    MSG_CONTINUOUS = 150, // EndOfContinuousUpdates / EnableContinuousUpdates
    MSG_FENCE = 248,
    FENCE_MAX_PAYLOAD = 64
};
// Fence flags: BlockBefore, BlockAfter, SyncNext. Messages are read, processed and answered one
// after the other by one thread, so all three hold without doing anything.
#define FENCE_SUPPORTED 7u
#define FENCE_REQUEST 0x80000000u
#define PROBE_EVERY_US 1000000
#define PROBE_LEN 8 // "VVrt" and a 32-bit number

void vv_options_default(vv_options *o)
{
    o->shared = 1;
    o->view_only = 0;
    o->jpeg_quality = 6;
    o->compress_level = 6;
    o->flow_control = 1;
    o->h264_max_pixels = 0;
}

vv_client *vv_client_new(const vv_callbacks *cb, const vv_options *opt)
{
    vv_client *c = calloc(1, sizeof(*c));
    if (!c)
        return NULL;
    if (cb)
        c->cb = *cb;
    if (opt)
        c->opt = *opt;
    else
        vv_options_default(&c->opt);
    c->fd = c->wake[0] = c->wake[1] = -1;
    pthread_mutex_init(&c->fb_lock, NULL);
    pthread_mutex_init(&c->out_lock, NULL);
    c->in.p = malloc(VV_BUF_SIZE);
    c->cbuf = malloc(VV_BUF_SIZE);
    c->zout = malloc(VV_BUF_SIZE);
    if (!c->in.p || !c->cbuf || !c->zout || pipe(c->wake) != 0) {
        vv_client_free(c);
        return NULL;
    }
    for (int i = 0; i < 2; i++) {
        fcntl(c->wake[i], F_SETFL, fcntl(c->wake[i], F_GETFL, 0) | O_NONBLOCK);
        fcntl(c->wake[i], F_SETFD, FD_CLOEXEC);
    }
    if (c->wake[0] >= FD_SETSIZE) {
        vv_client_free(c);
        return NULL;
    }
    return c;
}

void vv_client_free(vv_client *c)
{
    if (!c)
        return;
    if (c->fd >= 0)
        close(c->fd);
    vv_h264_reset(c);
    for (int i = 0; i < 2; i++)
        if (c->wake[i] >= 0)
            close(c->wake[i]);
    if (c->zlib_stream.ready)
        inflateEnd(&c->zlib_stream.z);
    if (c->zrle_stream.ready)
        inflateEnd(&c->zrle_stream.z);
    for (int i = 0; i < 4; i++)
        if (c->tight_stream[i].ready)
            inflateEnd(&c->tight_stream[i].z);
    pthread_mutex_destroy(&c->fb_lock);
    pthread_mutex_destroy(&c->out_lock);
    free(c->fb);
    free(c->name);
    free(c->out);
    free(c->in.p);
    free(c->cbuf);
    free(c->zout);
    free(c->tmp);
    free(c);
}

vv_err vv_client_errcode(const vv_client *c) { return c->err; }
const char *vv_client_error(const vv_client *c) { return c->errmsg; }
const char *vv_client_desktop_name(const vv_client *c) { return c->name ? c->name : ""; }

void vv_client_lock(vv_client *c) { pthread_mutex_lock(&c->fb_lock); }
void vv_client_unlock(vv_client *c) { pthread_mutex_unlock(&c->fb_lock); }

const uint32_t *vv_client_fb(vv_client *c, int *w, int *h)
{
    if (w)
        *w = c->fb ? c->width : 0;
    if (h)
        *h = c->fb ? c->height : 0;
    return c->fb;
}

uint64_t vv_client_bytes_in(const vv_client *c)
{
    vv_client *m = (vv_client *)c;
    pthread_mutex_lock(&m->out_lock);
    uint64_t n = m->bytes_in;
    pthread_mutex_unlock(&m->out_lock);
    return n;
}

void vv_client_get_stats(const vv_client *c, vv_stats *s)
{
    vv_client *m = (vv_client *)c;
    pthread_mutex_lock(&m->out_lock);
    *s = m->stats;
    s->bytes_in = m->bytes_in;

    uint64_t now = vv_now_us(), slot = now / VV_SLOT_US, bytes = 0;
    uint32_t frames = 0;
    for (int i = 0; i < VV_RATE_SLOTS; i++) {
        uint64_t age = slot - m->rate[i].slot;
        if (age >= 1 && age <= 10) {
            bytes += m->rate[i].bytes;
            frames += m->rate[i].frames;
        }
    }
    s->fps = (float)frames;
    s->kbps = (float)bytes / 1024;

    uint32_t low = 0;
    for (int i = 0; i < VV_RTT_KEEP; i++)
        if (m->rtt[i].at && now - m->rtt[i].at <= 10000000 && (!low || m->rtt[i].us < low))
            low = m->rtt[i].us;
    s->rtt_min_us = low ? low : s->rtt_us;
    pthread_mutex_unlock(&m->out_lock);
}

// ---- client to server messages ----

static void put16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v >> 16);
    put16(p + 2, v & 0xffff);
}

// ---- Round trip ----
//
// With a server that speaks Fence (it sent one, or EndOfContinuousUpdates) we send our own, with the
// Request bit alone. BlockBefore would let the server hold the answer until everything before it has
// taken effect (a pending update request, for instance), BlockAfter and SyncNext would stall what
// follows: none of that is wanted in a measurement. The answer still travels behind the updates the
// server has already written, so the time is the network round trip plus the queue in front of it,
// as input feels it.
//
// No timer: a probe leaves with the start of an update or with an input message, at most once a
// second, so an idle screen causes no traffic at all.
//
// Without Fence there is no estimate: the server holds an incremental update request until the
// screen changes, so the time to the next update says nothing about the network.
static void probe(vv_client *c)
{
    uint8_t m[9 + PROBE_LEN] = {MSG_FENCE};
    pthread_mutex_lock(&c->out_lock);
    uint64_t now = vv_now_us();
    int due = c->peer_fence && c->ready && (!c->probe_at || now - c->probe_at >= PROBE_EVERY_US);
    if (due) {
        uint32_t seq = c->probe_seq++;
        c->probe_at = now;
        c->probe[seq % VV_PROBES].seq = seq;
        c->probe[seq % VV_PROBES].at = now;
        put32(m + 4, FENCE_REQUEST);
        m[8] = PROBE_LEN;
        memcpy(m + 9, "VVrt", 4);
        put32(m + 13, seq);
    }
    pthread_mutex_unlock(&c->out_lock);
    if (due)
        vv_send(c, m, sizeof(m), NULL, 0, 1);
}

// The server answered a fence: if it is one of ours still waiting, take the sample.
static void probe_answer(vv_client *c, const uint8_t *payload, unsigned len)
{
    if (len != PROBE_LEN || memcmp(payload, "VVrt", 4))
        return;
    uint32_t seq = vv_be32(payload + 4);
    pthread_mutex_lock(&c->out_lock);
    uint64_t now = vv_now_us(), at = c->probe[seq % VV_PROBES].at;
    if (at && c->probe[seq % VV_PROBES].seq == seq && now >= at && now - at < UINT32_MAX) {
        c->probe[seq % VV_PROBES].at = 0;
        uint32_t us = (uint32_t)(now - at);
        vv_stats *s = &c->stats;
        c->rtt[s->rtt_samples % VV_RTT_KEEP].at = now;
        c->rtt[s->rtt_samples % VV_RTT_KEEP].us = us;
        s->rtt_avg_us = s->rtt_samples ? (uint32_t)(((uint64_t)s->rtt_avg_us * 7 + us) / 8) : us;
        s->rtt_us = us;
        s->rtt_samples++;
    }
    pthread_mutex_unlock(&c->out_lock);
}

// Called by the network thread when the server shows that it knows Fence.
static void fence_supported(vv_client *c)
{
    if (!c->opt.flow_control)
        return; // we did not offer it
    pthread_mutex_lock(&c->out_lock);
    int first = !c->peer_fence;
    c->peer_fence = 1;
    c->stats.fence = 1;
    pthread_mutex_unlock(&c->out_lock);
    if (first)
        probe(c);
}

static void input_size(vv_client *c, int *w, int *h)
{
    pthread_mutex_lock(&c->out_lock);
    *w = c->in_w;
    *h = c->in_h;
    pthread_mutex_unlock(&c->out_lock);
}

static void request_update(vv_client *c, int incremental, int if_ready)
{
    int w, h;
    input_size(c, &w, &h);
    uint8_t m[10] = {3, (uint8_t)incremental};
    put16(m + 6, (unsigned)w);
    put16(m + 8, (unsigned)h);
    vv_send(c, m, sizeof(m), NULL, 0, if_ready);
}

void vv_client_request_full(vv_client *c) { request_update(c, 0, 1); }

// Turns continuous updates on for the whole screen, or moves the area after a resize.
static void enable_continuous(vv_client *c)
{
    uint8_t m[10] = {MSG_CONTINUOUS, 1};
    put16(m + 6, (unsigned)c->width);
    put16(m + 8, (unsigned)c->height);
    vv_send(c, m, sizeof(m), NULL, 0, 0);
    c->continuous = 1;
    pthread_mutex_lock(&c->out_lock);
    c->stats.continuous = 1;
    pthread_mutex_unlock(&c->out_lock);
}

void vv_client_pointer(vv_client *c, int x, int y, int buttons)
{
    if (c->opt.view_only)
        return;
    int w, h;
    input_size(c, &w, &h);
    if (w <= 0 || h <= 0)
        return;
    x = x < 0 ? 0 : x >= w ? w - 1 : x;
    y = y < 0 ? 0 : y >= h ? h - 1 : y;
    uint8_t m[6] = {5, (uint8_t)buttons};
    put16(m + 2, (unsigned)x);
    put16(m + 4, (unsigned)y);
    vv_send(c, m, sizeof(m), NULL, 0, 1);
    probe(c);
}

void vv_client_key(vv_client *c, uint32_t keysym, int down)
{
    if (c->opt.view_only || !keysym)
        return;
    uint8_t m[8] = {4, down ? 1 : 0};
    put32(m + 4, keysym);
    vv_send(c, m, sizeof(m), NULL, 0, 1);
    probe(c);
}

void vv_client_cut_text(vv_client *c, const char *latin1, size_t len)
{
    if (c->opt.view_only || (!latin1 && len))
        return;
    if (len > VV_MAX_CUT)
        len = VV_MAX_CUT;
    uint8_t m[8] = {6};
    put32(m + 4, (uint32_t)len);
    vv_send(c, m, sizeof(m), latin1, len, 1);
    probe(c);
}

// ---- handshake ----

static void publish_size(vv_client *c)
{
    pthread_mutex_lock(&c->out_lock);
    c->in_w = c->width;
    c->in_h = c->height;
    pthread_mutex_unlock(&c->out_lock);
}

static int resize_fb(vv_client *c, uint32_t w, uint32_t h)
{
    if (!w || !h)
        return vv_fail(c, VV_ERR_PROTOCOL, "Empty screen size");
    if (w > VV_MAX_DIM || h > VV_MAX_DIM)
        return vv_fail(c, VV_ERR_MEMORY, "Screen too large (%ux%u)", w, h);
    uint32_t *fb = calloc((size_t)w * h, 4);
    if (!fb)
        return vv_fail(c, VV_ERR_MEMORY, "Out of memory for a %ux%u screen", w, h);
    vv_client_lock(c);
    free(c->fb);
    c->fb = fb;
    c->width = (int)w;
    c->height = (int)h;
    vv_client_unlock(c);
    publish_size(c);
    if (c->cb.resize)
        c->cb.resize(c->cb.ctx, (int)w, (int)h);
    return 0;
}

// Reads a length-prefixed reason string into buf (truncated, NUL terminated). Best effort.
static void read_reason(vv_client *c, char *buf, size_t size)
{
    vv_err saved = c->err;
    uint32_t len;
    buf[0] = 0;
    if (vv_read_u32(c, &len) == 0) {
        size_t n = len < size - 1 ? len : size - 1;
        if (vv_read(c, buf, n) == 0)
            buf[n] = 0;
        else
            buf[0] = 0;
    }
    c->err = saved; // the caller reports its own error
}

static int refused(vv_client *c)
{
    char reason[MAX_REASON];
    read_reason(c, reason, sizeof(reason));
    return vv_fail(c, VV_ERR_NO_SECURITY, "Connection refused by the server: %s",
                   reason[0] ? reason : "no reason given");
}

static int digits(const uint8_t *p)
{
    int v = 0;
    for (int i = 0; i < 3; i++) {
        if (p[i] < '0' || p[i] > '9')
            return -1;
        v = v * 10 + (p[i] - '0');
    }
    return v;
}

static int security(vv_client *c, const char *password)
{
    const uint8_t *p = vv_get(c, 12);
    if (!p)
        return -1;
    int major = digits(p + 4), minor = digits(p + 8);
    if (memcmp(p, "RFB ", 4) || p[7] != '.' || p[11] != '\n' || major < 3 || minor < 0)
        return vv_fail(c, VV_ERR_PROTOCOL, "Not a VNC server, or unsupported protocol version");
    int version = major > 3 || minor >= 8 ? 8 : minor == 7 ? 7 : 3;
    char reply[13] = "RFB 003.008\n";
    reply[10] = (char)('0' + version);
    vv_send(c, reply, 12, NULL, 0, 0);

    int have_password = password && password[0];
    uint32_t type = 0;
    if (version == 3) {
        if (vv_read_u32(c, &type))
            return -1;
        if (type == 0)
            return refused(c);
        if (type != 1 && type != 2)
            return vv_fail(c, VV_ERR_NO_SECURITY, "Unsupported security type %u", type);
    } else {
        if (!(p = vv_get(c, 1)))
            return -1;
        unsigned n = *p;
        if (!n)
            return refused(c);
        if (!(p = vv_get(c, n)))
            return -1;
        int none = memchr(p, 1, n) != NULL, vnc = memchr(p, 2, n) != NULL;
        if (vnc && (have_password || !none))
            type = 2;
        else if (none)
            type = 1;
        else
            return vv_fail(c, VV_ERR_NO_SECURITY, "The server requires an unsupported security type (%u)", p[0]);
        if (type == 2 && !have_password)
            return vv_fail(c, VV_ERR_NEED_PASSWORD, "The server requires a password");
        uint8_t choice = (uint8_t)type;
        vv_send(c, &choice, 1, NULL, 0, 0);
    }

    if (type == 2) {
        if (!have_password)
            return vv_fail(c, VV_ERR_NEED_PASSWORD, "The server requires a password");
        uint8_t challenge[16], response[16];
        if (vv_read(c, challenge, sizeof(challenge)))
            return -1;
        vv_des_vnc_response(password, challenge, response);
        vv_send(c, response, sizeof(response), NULL, 0, 0);
    }

    if (type == 2 || version == 8) {
        uint32_t result;
        if (vv_read_u32(c, &result))
            return -1;
        if (result) {
            char reason[MAX_REASON] = "";
            if (version == 8)
                read_reason(c, reason, sizeof(reason));
            return vv_fail(c, VV_ERR_AUTH_FAILED, "Authentication failed%s%s", reason[0] ? ": " : "", reason);
        }
    }
    return 0;
}

static int valid_utf8(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n;) {
        uint8_t b = p[i];
        int more = b < 0x80 ? 0 : (b & 0xe0) == 0xc0 ? 1 : (b & 0xf0) == 0xe0 ? 2 : (b & 0xf8) == 0xf0 ? 3 : -1;
        if (more < 0 || b == 0xc0 || b == 0xc1 || b > 0xf4 || (size_t)more >= n - i)
            return 0;
        for (int k = 1; k <= more; k++)
            if ((p[i + k] & 0xc0) != 0x80)
                return 0;
        if ((b == 0xe0 && p[i + 1] < 0xa0) || (b == 0xed && p[i + 1] > 0x9f) || (b == 0xf0 && p[i + 1] < 0x90) ||
            (b == 0xf4 && p[i + 1] > 0x8f))
            return 0;
        i += (size_t)more + 1;
    }
    return 1;
}

// Desktop name: UTF-8 if it looks like it, otherwise converted from Latin-1.
static int read_name(vv_client *c, uint32_t len)
{
    if (len > MAX_NAME)
        return vv_fail(c, VV_ERR_PROTOCOL, "Desktop name too long");
    uint8_t *raw = vv_scratch(c, (size_t)len + 1);
    if (!raw || vv_read(c, raw, len))
        return -1;
    free(c->name);
    c->name = malloc((size_t)len * 2 + 1);
    if (!c->name)
        return vv_fail(c, VV_ERR_MEMORY, "Out of memory");
    if (valid_utf8(raw, len)) {
        memcpy(c->name, raw, len);
        c->name[len] = 0;
    } else {
        char *d = c->name;
        for (uint32_t i = 0; i < len; i++) {
            if (raw[i] < 0x80) {
                *d++ = (char)raw[i];
            } else {
                *d++ = (char)(0xc0 | (raw[i] >> 6));
                *d++ = (char)(0x80 | (raw[i] & 0x3f));
            }
        }
        *d = 0;
    }
    return 0;
}

static void send_formats(vv_client *c)
{
    // SetPixelFormat: 32 bpp, depth 24, little endian, true colour, max 255, shifts 16/8/0.
    static const uint8_t format[20] = {0, 0, 0, 0, 32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0};
    vv_send(c, format, sizeof(format), NULL, 0, 0);
}

static void send_encodings(vv_client *c)
{
    int32_t list[16];
    int n = 0;
    if (c->h264_on)
        list[n++] = ENC_H264;
    list[n++] = ENC_TIGHT;
    list[n++] = ENC_ZRLE;
    list[n++] = ENC_HEXTILE;
    list[n++] = ENC_ZLIB;
    list[n++] = ENC_RRE;
    list[n++] = ENC_COPYRECT;
    list[n++] = ENC_RAW;
    list[n++] = ENC_DESKTOP_SIZE;
    list[n++] = ENC_EXT_DESKTOP_SIZE;
    list[n++] = ENC_LAST_RECT;
    if (c->opt.flow_control) {
        list[n++] = ENC_FENCE;
        list[n++] = ENC_CONTINUOUS;
    }
    if (c->cb.decode_jpeg && c->opt.jpeg_quality >= 0)
        list[n++] = ENC_QUALITY_0 + (c->opt.jpeg_quality > 9 ? 9 : c->opt.jpeg_quality);
    if (c->opt.compress_level >= 0)
        list[n++] = ENC_COMPRESS_0 + (c->opt.compress_level > 9 ? 9 : c->opt.compress_level);

    const int32_t *src = list;
    if (c->n_encodings > 0 && c->n_encodings <= 16) {
        src = c->test_encodings;
        n = c->n_encodings;
    }
    uint8_t m[4 + 16 * 4] = {2};
    put16(m + 2, (unsigned)n);
    for (int i = 0; i < n; i++)
        put32(m + 4 + 4 * i, (uint32_t)src[i]);
    vv_send(c, m, 4 + 4 * (size_t)n, NULL, 0, 0);
}

int vv_client_handshake(vv_client *c, const char *password)
{
    if (vv_stopped(c))
        return -1;
    if (c->fd < 0 || c->err != VV_OK || c->ready)
        return vv_fail(c, VV_ERR_IO, "Not connected");
    if (security(c, password))
        return -1;

    uint8_t shared = c->opt.shared ? 1 : 0;
    vv_send(c, &shared, 1, NULL, 0, 0);

    const uint8_t *p = vv_get(c, 24);
    if (!p)
        return -1;
    uint32_t w = vv_be16(p), h = vv_be16(p + 2), name_len = vv_be32(p + 20);
    if (read_name(c, name_len) || resize_fb(c, w, h))
        return -1;
    send_formats(c);
    vv_h264_update(c);
    send_encodings(c);
    request_update(c, 0, 0);
    pthread_mutex_lock(&c->out_lock);
    c->ready = 1;
    pthread_mutex_unlock(&c->out_lock);
    return 0;
}

// ---- server messages ----

// DesktopSize and ExtendedDesktopSize. *resized is set if the framebuffer was reallocated.
static int desktop_size(vv_client *c, uint32_t w, uint32_t h, int *resized)
{
    if (w == (uint32_t)c->width && h == (uint32_t)c->height)
        return 0;
    *resized = 1;
    vv_h264_reset(c); // before the resize callback: the rectangles are gone
    if (resize_fb(c, w, h))
        return -1;
    if (vv_h264_update(c))
        c->h264_renegotiate = 1;
    return 0;
}

static int framebuffer_update(vv_client *c)
{
    const uint8_t *p = vv_get(c, 3);
    if (!p)
        return -1;
    unsigned count = vv_be16(p + 1);
    int resized = 0;
    uint64_t start = vv_now_us(), waited = c->wait_us;

    // Ask for the next one now: the server can prepare it while this one arrives and is decoded.
    if (!c->continuous && !c->lockstep)
        request_update(c, 1, 0);
    probe(c);

    for (unsigned i = 0; i < count; i++) {
        if (!(p = vv_get(c, 12)))
            return -1;
        int x = (int)vv_be16(p), y = (int)vv_be16(p + 2);
        int w = (int)vv_be16(p + 4), h = (int)vv_be16(p + 6);
        int32_t enc = (int32_t)vv_be32(p + 8);

        if (enc == ENC_LAST_RECT)
            break;
        if (enc == ENC_DESKTOP_SIZE) {
            if (desktop_size(c, (uint32_t)w, (uint32_t)h, &resized))
                return -1;
            continue;
        }
        if (enc == ENC_EXT_DESKTOP_SIZE) {
            if (!(p = vv_get(c, 4)) || vv_skip(c, (size_t)p[0] * 16))
                return -1;
            // x = reason (1: reply to our request), y = status (0: success).
            if (!(x == 1 && y != 0) && desktop_size(c, (uint32_t)w, (uint32_t)h, &resized))
                return -1;
            continue;
        }

        if (x + w > c->width || y + h > c->height)
            return vv_fail(c, VV_ERR_PROTOCOL, "Rectangle %dx%d+%d+%d outside the %dx%d screen", w, h, x, y,
                           c->width, c->height);
        int rc;
        switch (enc) {
        case ENC_RAW: rc = vv_dec_raw(c, x, y, w, h); break;
        case ENC_COPYRECT: rc = vv_dec_copyrect(c, x, y, w, h); break;
        case ENC_RRE: rc = vv_dec_rre(c, x, y, w, h); break;
        case ENC_HEXTILE: rc = vv_dec_hextile(c, x, y, w, h); break;
        case ENC_ZLIB: rc = vv_dec_zlib(c, x, y, w, h); break;
        case ENC_TIGHT: rc = vv_dec_tight(c, x, y, w, h); break;
        case ENC_ZRLE: rc = vv_dec_zrle(c, x, y, w, h); break;
        case ENC_H264:
            if (!c->h264_offered)
                return vv_fail(c, VV_ERR_PROTOCOL, "H.264 was not asked for");
            rc = vv_dec_h264(c, x, y, w, h);
            if (rc < 0)
                return -1;
            if (!rc)
                continue; // nothing drawn
            rc = 0;
            break;
        default: return vv_fail(c, VV_ERR_PROTOCOL, "Unknown encoding %d", (int)enc);
        }
        if (rc)
            return -1;
        if (w && h && c->cb.update)
            c->cb.update(c->cb.ctx, x, y, w, h);
    }
    if (c->cb.frame_done)
        c->cb.frame_done(c->cb.ctx);

    uint64_t total = vv_now_us() - start;
    waited = c->wait_us - waited;
    pthread_mutex_lock(&c->out_lock);
    c->stats.frames++;
    vv_rate_now(c)->frames++;
    c->stats.wait_us += waited;
    c->stats.busy_us += total > waited ? total - waited : 0;
    pthread_mutex_unlock(&c->out_lock);

    int refresh = c->h264_refresh;
    c->h264_refresh = 0;
    if (c->h264_renegotiate) {
        c->h264_renegotiate = 0;
        send_encodings(c); // before the request that follows
    }
    if (resized) {
        if (c->continuous)
            enable_continuous(c); // first: a server may drop pending requests here
        request_update(c, 0, 0);
    } else if (refresh) {
        request_update(c, 0, 0);
    } else if (!c->continuous && c->lockstep) {
        request_update(c, 1, 0);
    }
    return 0;
}

static int server_fence(vv_client *c)
{
    const uint8_t *p = vv_get(c, 8);
    if (!p)
        return -1;
    uint32_t flags = vv_be32(p + 3);
    unsigned len = p[7];
    if (len > FENCE_MAX_PAYLOAD)
        return vv_fail(c, VV_ERR_PROTOCOL, "Fence payload too long (%u bytes)", len);
    uint8_t m[9 + FENCE_MAX_PAYLOAD] = {MSG_FENCE};
    if (vv_read(c, m + 9, len))
        return -1;
    if (!(flags & FENCE_REQUEST)) { // an answer to one of ours
        probe_answer(c, m + 9, len);
        fence_supported(c);
        return 0;
    }
    put32(m + 4, flags & FENCE_SUPPORTED);
    m[8] = (uint8_t)len;
    vv_send(c, m, 9 + len, NULL, 0, 0);
    pthread_mutex_lock(&c->out_lock);
    c->stats.fences++;
    pthread_mutex_unlock(&c->out_lock);
    fence_supported(c); // after the answer, which the server may be waiting for
    return 0;
}

static int server_cut_text(vv_client *c)
{
    const uint8_t *p = vv_get(c, 7);
    if (!p)
        return -1;
    uint32_t len = vv_be32(p + 3);
    if (len > VV_MAX_CUT_SKIP)
        return vv_fail(c, VV_ERR_PROTOCOL, "Clipboard text too long (%u bytes)", len);
    size_t keep = len < VV_MAX_CUT ? len : VV_MAX_CUT;
    uint8_t *text = vv_scratch(c, keep + 1);
    if (!text || vv_read(c, text, keep) || vv_skip(c, len - keep))
        return -1;
    if (c->cb.cut_text)
        c->cb.cut_text(c->cb.ctx, (const char *)text, keep);
    return 0;
}

int vv_client_run(vv_client *c)
{
    if (vv_stopped(c))
        return -1;
    if (!c->ready)
        return vv_fail(c, VV_ERR_IO, "Not connected");
    while (c->err == VV_OK && !vv_stopped(c)) {
        const uint8_t *p = vv_get(c, 1);
        if (!p)
            break;
        switch (*p) {
        case 0:
            framebuffer_update(c);
            break;
        case 1: // SetColourMapEntries: we always use true colour
            if ((p = vv_get(c, 5)))
                vv_skip(c, (size_t)vv_be16(p + 3) * 6);
            break;
        case 2:
            if (c->cb.bell)
                c->cb.bell(c->cb.ctx);
            break;
        case 3:
            server_cut_text(c);
            break;
        case MSG_CONTINUOUS: // the server supports them (we never turn them off)
            if (!c->continuous)
                enable_continuous(c);
            fence_supported(c); // a server only announces them if it has fences too
            break;
        case MSG_FENCE:
            server_fence(c);
            break;
        default:
            vv_fail(c, VV_ERR_PROTOCOL, "Unknown message type %u from the server", *p);
            break;
        }
    }
    vv_h264_reset(c); // the decoders are large and of no more use
    vv_stopped(c); // a stop request wins over the errors it may have caused
    pthread_mutex_lock(&c->out_lock);
    c->ready = 0;
    pthread_mutex_unlock(&c->out_lock);
    return -1;
}
