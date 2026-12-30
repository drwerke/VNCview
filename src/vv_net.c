// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Errors, non-blocking socket I/O, buffered input, queued output, TCP connect.

#include "vv_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

int vv_fail(vv_client *c, vv_err code, const char *fmt, ...)
{
    if (c->err == VV_OK) { // keep the first error
        c->err = code;
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(c->errmsg, sizeof(c->errmsg), fmt, ap);
        va_end(ap);
    }
    return -1;
}

int vv_stopped(vv_client *c)
{
    if (!__atomic_load_n(&c->stop, __ATOMIC_ACQUIRE))
        return 0;
    c->err = VV_ERR_STOPPED;
    snprintf(c->errmsg, sizeof(c->errmsg), "Stopped");
    return 1;
}

static void wake(vv_client *c)
{
    char b = 0;
    ssize_t n = write(c->wake[1], &b, 1); // a full pipe already wakes the reader
    (void)n;
}

static void drain_wake(vv_client *c)
{
    char b[64];
    while (read(c->wake[0], b, sizeof(b)) > 0) {
    }
}

void vv_client_stop(vv_client *c)
{
    __atomic_store_n(&c->stop, 1, __ATOMIC_RELEASE);
    wake(c);
}

// Sends queued output without blocking. out_lock held.
static void flush_locked(vv_client *c)
{
    size_t done = 0;
    while (done < c->out_len && !c->out_error) {
        ssize_t n = send(c->fd, c->out + done, c->out_len - done, MSG_NOSIGNAL);
        if (n >= 0)
            done += (size_t)n;
        else if (errno == EAGAIN || errno == EWOULDBLOCK)
            break;
        else if (errno != EINTR)
            c->out_error = errno;
    }
    if (done) {
        memmove(c->out, c->out + done, c->out_len - done);
        c->out_len -= done;
    }
}

void vv_send(vv_client *c, const void *head, size_t head_len, const void *body, size_t body_len, int if_ready)
{
    pthread_mutex_lock(&c->out_lock);
    size_t total = head_len + body_len;
    if (c->fd >= 0 && !c->out_error && (!if_ready || c->ready) && c->out_len + total <= VV_MAX_OUT) {
        if (c->out_len + total > c->out_cap) {
            size_t cap = c->out_cap ? c->out_cap : 1024;
            while (cap < c->out_len + total)
                cap *= 2;
            uint8_t *p = realloc(c->out, cap);
            if (p) {
                c->out = p;
                c->out_cap = cap;
            }
        }
        if (c->out_len + total <= c->out_cap) {
            memcpy(c->out + c->out_len, head, head_len);
            if (body_len)
                memcpy(c->out + c->out_len + head_len, body, body_len);
            c->out_len += total;
            flush_locked(c);
            if (c->out_len || c->out_error)
                wake(c); // the network thread finishes the job
        }
    }
    pthread_mutex_unlock(&c->out_lock);
}

uint64_t vv_now_us(void)
{
#ifdef __APPLE__ // clock_gettime is iOS 10+
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000 + (uint64_t)tv.tv_usec;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000;
#endif
}

static int64_t now_ms(void) { return (int64_t)(vv_now_us() / 1000); }

// Receives at least one byte into dst. Waits for input, flushing pending output meanwhile.
static ssize_t receive(vv_client *c, void *dst, size_t max)
{
    for (;;) {
        if (vv_stopped(c))
            return -1;
        pthread_mutex_lock(&c->out_lock);
        flush_locked(c);
        int pending = c->out_len > 0, out_error = c->out_error;
        pthread_mutex_unlock(&c->out_lock);

        ssize_t n = recv(c->fd, dst, max, 0);
        if (n > 0) {
            pthread_mutex_lock(&c->out_lock);
            c->bytes_in += (uint64_t)n;
            vv_rate_now(c)->bytes += (uint64_t)n;
            pthread_mutex_unlock(&c->out_lock);
            return n;
        }
        if (n == 0 || errno == ECONNRESET)
            return vv_fail(c, VV_ERR_CLOSED, "The server closed the connection");
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return vv_fail(c, VV_ERR_IO, "Read error: %s", strerror(errno));
        // Checked after the read so that a server's last words (auth failure) are not lost.
        if (out_error)
            return vv_fail(c, out_error == EPIPE || out_error == ECONNRESET ? VV_ERR_CLOSED : VV_ERR_IO,
                           "Write error: %s", strerror(out_error));

        fd_set rd, wr;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        FD_SET(c->fd, &rd);
        FD_SET(c->wake[0], &rd);
        if (pending)
            FD_SET(c->fd, &wr);
        int top = c->fd > c->wake[0] ? c->fd : c->wake[0];
        uint64_t before = vv_now_us();
        int ready = select(top + 1, &rd, &wr, NULL, NULL);
        c->wait_us += vv_now_us() - before;
        if (ready < 0) {
            if (errno != EINTR)
                return vv_fail(c, VV_ERR_IO, "select: %s", strerror(errno));
            continue;
        }
        if (FD_ISSET(c->wake[0], &rd))
            drain_wake(c);
    }
}

int vv_need(vv_client *c, size_t n)
{
    vv_buf *b = &c->in;
    if (b->w - b->r >= n)
        return 0;
    if (b->r) {
        memmove(b->p, b->p + b->r, b->w - b->r);
        b->w -= b->r;
        b->r = 0;
    }
    while (b->w < n) {
        ssize_t got = receive(c, b->p + b->w, VV_BUF_SIZE - b->w);
        if (got < 0)
            return -1;
        b->w += (size_t)got;
    }
    return 0;
}

const uint8_t *vv_get(vv_client *c, size_t n)
{
    if (vv_need(c, n))
        return NULL;
    const uint8_t *p = c->in.p + c->in.r;
    c->in.r += n;
    return p;
}

int vv_read(vv_client *c, void *dst, size_t n)
{
    uint8_t *d = dst;
    vv_buf *b = &c->in;
    size_t have = b->w - b->r;
    if (have > n)
        have = n;
    memcpy(d, b->p + b->r, have);
    b->r += have;
    d += have;
    n -= have;
    while (n >= VV_BUF_SIZE / 2) { // large: straight into the destination
        ssize_t got = receive(c, d, n);
        if (got < 0)
            return -1;
        d += got;
        n -= (size_t)got;
    }
    if (n) {
        if (vv_need(c, n))
            return -1;
        memcpy(d, b->p + b->r, n);
        b->r += n;
    }
    return 0;
}

int vv_skip(vv_client *c, size_t n)
{
    while (n) {
        size_t step = n < VV_BUF_SIZE ? n : VV_BUF_SIZE;
        if (!vv_get(c, step))
            return -1;
        n -= step;
    }
    return 0;
}

int vv_read_u32(vv_client *c, uint32_t *v)
{
    const uint8_t *p = vv_get(c, 4);
    if (!p)
        return -1;
    *v = vv_be32(p);
    return 0;
}

uint8_t *vv_scratch(vv_client *c, size_t n)
{
    if (n > c->tmp_cap) {
        uint8_t *p = realloc(c->tmp, n);
        if (!p) {
            vv_fail(c, VV_ERR_MEMORY, "Out of memory");
            return NULL;
        }
        c->tmp = p;
        c->tmp_cap = n;
    }
    return c->tmp;
}

// Returns a connected non-blocking socket, or -1 with *error set (0: stopped).
static int try_connect(vv_client *c, const struct addrinfo *ai, int64_t deadline, int *error)
{
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0) {
        *error = errno;
        return -1;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (fd >= FD_SETSIZE || flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        *error = fd >= FD_SETSIZE ? EMFILE : errno;
        goto fail;
    }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
        return fd;
    if (errno != EINPROGRESS && errno != EINTR) {
        *error = errno;
        goto fail;
    }
    for (;;) {
        if (vv_stopped(c)) {
            *error = 0;
            goto fail;
        }
        int64_t left = deadline - now_ms();
        if (left <= 0) {
            *error = ETIMEDOUT;
            goto fail;
        }
        struct timeval tv = {(time_t)(left / 1000), (int)(left % 1000) * 1000};
        fd_set rd, wr;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        FD_SET(c->wake[0], &rd);
        FD_SET(fd, &wr);
        int n = select((fd > c->wake[0] ? fd : c->wake[0]) + 1, &rd, &wr, NULL, &tv);
        if (n < 0 && errno != EINTR) {
            *error = errno;
            goto fail;
        }
        if (n <= 0)
            continue;
        if (FD_ISSET(c->wake[0], &rd))
            drain_wake(c);
        if (FD_ISSET(fd, &wr)) {
            int so = 0;
            socklen_t len = sizeof(so);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so, &len) < 0)
                so = errno;
            if (!so)
                return fd;
            *error = so;
            goto fail;
        }
    }
fail:
    close(fd);
    return -1;
}

int vv_client_connect(vv_client *c, const char *host, int port, int timeout_s)
{
    if (vv_stopped(c))
        return -1;
    if (c->fd >= 0)
        return vv_fail(c, VV_ERR_CONNECT, "Already connected");
    if (!host || !*host || port <= 0 || port > 65535)
        return vv_fail(c, VV_ERR_RESOLVE, "Invalid host or port");

    char service[16];
    snprintf(service, sizeof(service), "%d", port);
    struct addrinfo hints, *list = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo(host, service, &hints, &list);
    if (rc)
        return vv_fail(c, VV_ERR_RESOLVE, "Cannot resolve %s: %s", host, gai_strerror(rc));

    int64_t deadline = now_ms() + (int64_t)(timeout_s > 0 ? timeout_s : 30) * 1000;
    int fd = -1, error = 0;
    for (struct addrinfo *ai = list; ai && fd < 0; ai = ai->ai_next) {
        // Leave time for the remaining addresses (an unreachable IPv6 one must not eat it all).
        int64_t now = now_ms(), slice = deadline;
        if (ai->ai_next)
            slice = now + (deadline - now) / 2;
        fd = try_connect(c, ai, slice, &error);
        if (fd < 0 && vv_stopped(c))
            break;
    }
    freeaddrinfo(list);
    if (fd < 0) {
        if (vv_stopped(c))
            return -1;
        return vv_fail(c, VV_ERR_CONNECT, "Cannot connect to %s:%d: %s", host, port, strerror(error));
    }

    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    pthread_mutex_lock(&c->out_lock);
    c->fd = fd;
    pthread_mutex_unlock(&c->out_lock);
    return 0;
}
