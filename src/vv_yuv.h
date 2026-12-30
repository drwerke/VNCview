// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// YUV 4:2:0 to the framebuffer format (0x00RRGGBB). NEON on ARM, C elsewhere.
#ifndef VV_YUV_H
#define VV_YUV_H

#include <stdint.h>

// Fixed point, 6 fractional bits.
typedef struct vv_yuv_matrix {
    int yoff, y, rv, gu, gv, bu;
} vv_yuv_matrix;

// BT.601 or BT.709; full: levels 0..255 instead of the video range 16..235.
const vv_yuv_matrix *vv_yuv_matrix_for(int full, int bt709);

// dst_stride in pixels, the others in bytes. Any w and h; the chroma planes hold (w+1)/2 x (h+1)/2.
void vv_i420_to_bgrx(const uint8_t *y, int y_stride, const uint8_t *u, int u_stride, const uint8_t *v, int v_stride,
                     uint32_t *dst, int dst_stride, int w, int h, const vv_yuv_matrix *m);

#endif
