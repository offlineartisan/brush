// SPDX-License-Identifier: Apache-2.0
#ifndef BRUSH_RATTLE_H
#define BRUSH_RATTLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Decodes `count` packed 2+10+10+10-bit smallest-three quaternions into `dst`
// in (w, x, y, z) order with clamped radicand max(1.0 - sum_sq, 0.0) and
// precomputed scale (SQRT_2 / 1023.0) and offset (-0.5 * SQRT_2).
// Preconditions: src_len == count, dst_len == count * 4, valid non-overlapping buffers.
void brush_rattle_decode_quat_base(
    const uint32_t *src_ptr,
    size_t src_len,
    float *dst_ptr,
    size_t dst_len,
    size_t count);
void brush_rattle_decode_quat_opt(
    const uint32_t *src_ptr,
    size_t src_len,
    float *dst_ptr,
    size_t dst_len,
    size_t count);

#ifdef __cplusplus
}
#endif

#endif // BRUSH_RATTLE_H
