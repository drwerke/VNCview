// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// YUV 4:2:0 to 0x00RRGGBB (see vv_yuv.h). The NEON code gives the same pixels as the C code.

#include "vv_yuv.h"

#ifdef __ARM_NEON__
#include <arm_neon.h>
#endif

const vv_yuv_matrix *vv_yuv_matrix_for(int full, int bt709)
{
    static const vv_yuv_matrix m[4] = {
        {16, 75, 102, 25, 52, 129}, // 601 video
        {0, 64, 90, 22, 46, 113},   // 601 full
        {16, 75, 115, 14, 34, 135}, // 709 video
        {0, 64, 101, 12, 30, 119},  // 709 full
    };
    return &m[(bt709 ? 2 : 0) + (full ? 1 : 0)];
}

static inline uint32_t clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v; }

static inline uint32_t pixel(const vv_yuv_matrix *m, int y, int u, int v)
{
    int l = (y - m->yoff) * m->y + 32;
    u -= 128;
    v -= 128;
    return clamp8((l + m->rv * v) >> 6) << 16 | clamp8((l - m->gu * u - m->gv * v) >> 6) << 8 |
           clamp8((l + m->bu * u) >> 6);
}

// Two rows that share their chroma. On the last row of an odd height both rows are the same.
static inline void rows(const uint8_t *y0, const uint8_t *y1, const uint8_t *u, const uint8_t *v, uint32_t *d0,
                        uint32_t *d1, int w, const vv_yuv_matrix *m)
{
    int x = 0;
#ifdef __ARM_NEON__
    for (; x + 16 <= w; x += 16) {
        uint8x8_t u8 = vld1_u8(u + x / 2), v8 = vld1_u8(v + x / 2);
        int16x8_t us = vreinterpretq_s16_u16(vsubl_u8(u8, vdup_n_u8(128)));
        int16x8_t vs = vreinterpretq_s16_u16(vsubl_u8(v8, vdup_n_u8(128)));
        int16x8_t r1 = vmulq_n_s16(vs, (int16_t)m->rv);
        int16x8_t g1 = vmlaq_n_s16(vmulq_n_s16(us, (int16_t)m->gu), vs, (int16_t)m->gv);
        int16x8_t b1 = vmulq_n_s16(us, (int16_t)m->bu);
        int16x8x2_t r = vzipq_s16(r1, r1), g = vzipq_s16(g1, g1), b = vzipq_s16(b1, b1);
        for (int k = 0; k < 2; k++) {
            uint8x16_t yy = vld1q_u8((k ? y1 : y0) + x);
            uint8x8_t off = vdup_n_u8((uint8_t)m->yoff);
            int16x8_t lo = vmulq_n_s16(vreinterpretq_s16_u16(vsubl_u8(vget_low_u8(yy), off)), (int16_t)m->y);
            int16x8_t hi = vmulq_n_s16(vreinterpretq_s16_u16(vsubl_u8(vget_high_u8(yy), off)), (int16_t)m->y);
            uint8x16x4_t out;
            out.val[0] = vcombine_u8(vqrshrun_n_s16(vqaddq_s16(lo, b.val[0]), 6),
                                     vqrshrun_n_s16(vqaddq_s16(hi, b.val[1]), 6));
            out.val[1] = vcombine_u8(vqrshrun_n_s16(vqsubq_s16(lo, g.val[0]), 6),
                                     vqrshrun_n_s16(vqsubq_s16(hi, g.val[1]), 6));
            out.val[2] = vcombine_u8(vqrshrun_n_s16(vqaddq_s16(lo, r.val[0]), 6),
                                     vqrshrun_n_s16(vqaddq_s16(hi, r.val[1]), 6));
            out.val[3] = vdupq_n_u8(0);
            vst4q_u8((uint8_t *)((k ? d1 : d0) + x), out);
        }
    }
#endif
    for (; x < w; x++) {
        int cu = u[x / 2], cv = v[x / 2];
        d0[x] = pixel(m, y0[x], cu, cv);
        d1[x] = pixel(m, y1[x], cu, cv);
    }
}

void vv_i420_to_bgrx(const uint8_t *y, int y_stride, const uint8_t *u, int u_stride, const uint8_t *v, int v_stride,
                     uint32_t *dst, int dst_stride, int w, int h, const vv_yuv_matrix *m)
{
    for (int row = 0; row < h; row += 2) {
        int two = row + 1 < h;
        const uint8_t *y0 = y + (long)row * y_stride;
        uint32_t *d0 = dst + (long)row * dst_stride;
        rows(y0, two ? y0 + y_stride : y0, u + (long)(row / 2) * u_stride, v + (long)(row / 2) * v_stride, d0,
             two ? d0 + dst_stride : d0, w, m);
    }
}
