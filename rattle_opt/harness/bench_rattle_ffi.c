// SPDX-License-Identifier: Apache-2.0
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "brush_rattle.h"

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void decode_ref_f64(uint32_t value, double out[4]) {
    const uint32_t largest = (value >> 30) & 0x3u;
    const double s2 = 1.4142135623730950488;
    const double a = ((double)((value >> 20) & 0x3ffu) / 1023.0 - 0.5) * s2;
    const double b = ((double)((value >> 10) & 0x3ffu) / 1023.0 - 0.5) * s2;
    const double c = ((double)(value & 0x3ffu) / 1023.0 - 0.5) * s2;
    double rad = 1.0 - (a * a + b * b + c * c);
    if (rad < 0.0) rad = 0.0;
    const double d = sqrt(rad);
    out[0] = (largest == 0) ? d : a;
    out[1] = (largest == 0) ? a : ((largest == 1) ? d : b);
    out[2] = (largest < 2) ? b : ((largest == 2) ? d : c);
    out[3] = (largest == 3) ? d : c;
}

static void decode_native_branchless_submul(const uint32_t *src, float *dst, size_t n) {
    const float scale = 1.4142135381698608f / 1023.0f;
    for (size_t i = 0; i < n; i++) {
        uint32_t v = src[i];
        uint32_t il = v >> 30;
        float a = ((float)((v >> 20) & 0x3ffu) - 511.5f) * scale;
        float b = ((float)((v >> 10) & 0x3ffu) - 511.5f) * scale;
        float c = ((float)(v & 0x3ffu) - 511.5f) * scale;
        float rad = 1.0f - ((a * a + b * b) + c * c);
        if (rad < 0.0f) rad = 0.0f;
        float d = sqrtf(rad);
        dst[i * 4 + 0] = (il == 0) ? d : a;
        dst[i * 4 + 1] = (il == 0) ? a : ((il == 1) ? d : b);
        dst[i * 4 + 2] = (il < 2) ? b : ((il == 2) ? d : c);
        dst[i * 4 + 3] = (il == 3) ? d : c;
    }
}

static void decode_upstream_c(const uint32_t *src, float *dst, size_t n) {
    const float norm = 0.5f * 1.4142135381698608f;
    for (size_t i = 0; i < n; i++) {
        uint32_t v = src[i];
        uint32_t largest = (v >> 30) & 0x3u;
        float a = ((float)((v >> 20) & 0x3ffu) / 1023.0f - 0.5f) / norm;
        float b = ((float)((v >> 10) & 0x3ffu) / 1023.0f - 0.5f) / norm;
        float c = ((float)(v & 0x3ffu) / 1023.0f - 0.5f) / norm;
        float vals[3] = {a, b, c};
        float quat[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        quat[largest] = sqrtf(1.0f - ((a * a + b * b) + c * c));
        size_t ind = 0;
        for (size_t j = 0; j < 4; j++) {
            if (j != largest) quat[j] = vals[ind++];
        }
        memcpy(dst + i * 4, quat, sizeof(quat));
    }
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static uint32_t bits_f32(float x) {
    uint32_t u;
    memcpy(&u, &x, sizeof(u));
    return u;
}

int main(void) {
    const size_t n = 100003; // odd tail to exercise % 8 remainder
    uint32_t *src = malloc(n * sizeof(uint32_t));
    float *out_up = malloc(n * 4 * sizeof(float));
    float *out_nat = malloc(n * 4 * sizeof(float));
    float *out_base = malloc(n * 4 * sizeof(float));
    float *out_opt = malloc(n * 4 * sizeof(float));
    if (!src || !out_up || !out_nat || !out_base || !out_opt) return 2;

    uint32_t edges[] = {
        0x00000000u, 0x3fffffffu, 0x7fffffffu, 0xbfffffffu, 0xffffffffu,
        (0u << 30) | (512u << 20) | (512u << 10) | 512u,
        (1u << 30) | (511u << 20) | (511u << 10) | 511u,
        (2u << 30) | (0u << 20) | (0u << 10) | 1023u,
        (3u << 30) | (1023u << 20) | (1023u << 10) | 0u,
    };
    const size_t n_edges = sizeof(edges) / sizeof(edges[0]);
    for (size_t i = 0; i < n_edges; i++) src[i] = edges[i];

    uint64_t seed = 0x123456789abcdef0ULL;
    for (size_t i = n_edges; i < n; i++) {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        src[i] = (uint32_t)(seed >> 32);
    }

    decode_upstream_c(src, out_up, n);
    decode_native_branchless_submul(src, out_nat, n);
    brush_rattle_decode_quat_base(src, n, out_base, n * 4, n);
    brush_rattle_decode_quat_opt(src, n, out_opt, n * 4, n);

    size_t diff_base_opt = 0, diff_nat_opt = 0, up_nans = 0, opt_nans = 0;
    double max_err_up = 0.0, max_err_opt = 0.0;
    for (size_t i = 0; i < n; i++) {
        double ref[4];
        decode_ref_f64(src[i], ref);
        for (size_t j = 0; j < 4; j++) {
            size_t k = i * 4 + j;
            if (bits_f32(out_base[k]) != bits_f32(out_opt[k])) diff_base_opt++;
            if (bits_f32(out_nat[k]) != bits_f32(out_opt[k])) diff_nat_opt++;
            if (isnan(out_up[k])) up_nans++;
            if (isnan(out_opt[k])) opt_nans++;
            if (!isnan(out_up[k])) {
                double e = fabs((double)out_up[k] - ref[j]);
                if (e > max_err_up) max_err_up = e;
            }
            double eo = fabs((double)out_opt[k] - ref[j]);
            if (eo > max_err_opt) max_err_opt = eo;
        }
    }
    printf("PARITY: n=%zu diff(base,opt)=%zu diff(nat,opt)=%zu up_nans=%zu opt_nans=%zu max_err_up=%.3e max_err_opt=%.3e\n",
           n, diff_base_opt, diff_nat_opt, up_nans, opt_nans, max_err_up, max_err_opt);
    if (diff_base_opt != 0 || diff_nat_opt != 0 || opt_nans != 0) return 1;

    // Interleaved benchmark (30 rounds after warmup)
    const int rounds = 30;
    uint64_t t_up[30], t_nat[30], t_base[30], t_opt[30];
    for (int w = 0; w < 5; w++) {
        decode_upstream_c(src, out_up, n);
        decode_native_branchless_submul(src, out_nat, n);
        brush_rattle_decode_quat_base(src, n, out_base, n * 4, n);
        brush_rattle_decode_quat_opt(src, n, out_opt, n * 4, n);
    }
    for (int r = 0; r < rounds; r++) {
        for (int s = 0; s < 4; s++) {
            uint64_t t0 = now_ns();
            switch ((r + s) & 3) {
                case 0: decode_upstream_c(src, out_up, n); t_up[r] = now_ns() - t0; break;
                case 1: decode_native_branchless_submul(src, out_nat, n); t_nat[r] = now_ns() - t0; break;
                case 2: brush_rattle_decode_quat_base(src, n, out_base, n * 4, n); t_base[r] = now_ns() - t0; break;
                case 3: brush_rattle_decode_quat_opt(src, n, out_opt, n * 4, n); t_opt[r] = now_ns() - t0; break;
            }
        }
    }
    qsort(t_up, rounds, sizeof(uint64_t), cmp_u64);
    qsort(t_nat, rounds, sizeof(uint64_t), cmp_u64);
    qsort(t_base, rounds, sizeof(uint64_t), cmp_u64);
    qsort(t_opt, rounds, sizeof(uint64_t), cmp_u64);
    double bu = (double)t_up[rounds / 2];
    printf("BENCH (median of %d rounds, n=%zu):\n", rounds, n);
    printf("  upstream-c     : %7.1f us (%5.2f ns/q) 1.00x\n", bu / 1e3, bu / (double)n);
    printf("  native-submul  : %7.1f us (%5.2f ns/q) %.2fx\n", t_nat[rounds / 2] / 1e3, t_nat[rounds / 2] / (double)n, bu / t_nat[rounds / 2]);
    printf("  rattle-base    : %7.1f us (%5.2f ns/q) %.2fx\n", t_base[rounds / 2] / 1e3, t_base[rounds / 2] / (double)n, bu / t_base[rounds / 2]);
    printf("  rattle-opt-avx2: %7.1f us (%5.2f ns/q) %.2fx\n", t_opt[rounds / 2] / 1e3, t_opt[rounds / 2] / (double)n, bu / t_opt[rounds / 2]);
    return 0;
}
