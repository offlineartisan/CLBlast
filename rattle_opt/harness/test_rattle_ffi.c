/* SPDX-License-Identifier: Apache-2.0
 * Direct C FFI parity & 4-arm pinned CPU-0 benchmark harness comparing:
 *   1. upstream-shipped (`include/clblast_half.h`, unmodified)
 *   2. native-backport (branchless pure-C99/C++11 zero-LUT)
 *   3. rattle-base (`clblast_f32_to_f16_base` / `clblast_f16_to_f32_base` in `libclblast_rattle.so`)
 *   4. rattle-opt  (`clblast_f32_to_f16_opt`  / `clblast_f16_to_f32_opt`  in `libclblast_rattle.so`)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "clblast_half.h"
#include "clblast_rattle.h"

static inline uint32_t f32_to_u32(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof(u));
  return u;
}

static inline float u32_to_f32(uint32_t u) {
  float f;
  memcpy(&f, &u, sizeof(f));
  return f;
}

static inline half FloatToHalf_native(const float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  const uint32_t sign = (bits >> 16) & 0x8000u;
  const uint32_t abs_bits = bits & 0x7FFFFFFFu;

  const uint32_t m_lt_norm = 0u - ((abs_bits - 0x38800000u) >> 31);
  const uint32_t m_lt_ovf = 0u - ((abs_bits - 0x47800000u) >> 31);
  const uint32_t m_is_nan = 0u - ((0x7F800000u - abs_bits) >> 31);

  const uint32_t scaled_bits = (abs_bits + 0x0C000000u) & m_lt_norm;
  float scaled_f;
  memcpy(&scaled_f, &scaled_bits, sizeof(scaled_f));
  const uint32_t sub_val = (uint32_t)(int32_t)scaled_f;

  const uint32_t shifted = (abs_bits - 0x38000000u) >> 13;
  const uint32_t fin_val = (sub_val | (shifted & ~m_lt_norm)) & m_lt_ovf;
  const uint32_t ovf_val = (~m_lt_ovf & 0x7C00u) | (m_is_nan & (0x0200u | (shifted & 0x03FFu)));

  return (half)(sign | fin_val | ovf_val);
}

static inline float HalfToFloat_native(const half value) {
  const uint32_t h = value;
  const uint32_t sign = (h & 0x8000u) << 16;
  const uint32_t exp = (h >> 10) & 0x1Fu;
  const uint32_t mant = h & 0x03FFu;

  const float sub_f = (float)mant * 5.9604644775390625e-8f;
  uint32_t sub_bits;
  memcpy(&sub_bits, &sub_f, sizeof(sub_bits));

  const uint32_t m_zero = 0u - ((exp - 1u) >> 31);
  const uint32_t m_inf = 0u - ((30u - exp) >> 31);
  const uint32_t norm_bits = ((exp + 112u) << 23) | (m_inf & 0x7F800000u) | (mant << 13);
  const uint32_t fbits = sign | (sub_bits & m_zero) | (norm_bits & ~m_zero);
  float out;
  memcpy(&out, &fbits, sizeof(out));
  return out;
}

__attribute__((noinline)) static void batch_f2h_upstream(half* __restrict dst, const float* __restrict src, size_t n) {
  for (size_t i = 0; i < n; ++i) dst[i] = FloatToHalf(src[i]);
}
__attribute__((noinline)) static void batch_f2h_native(half* __restrict dst, const float* __restrict src, size_t n) {
  for (size_t i = 0; i < n; ++i) dst[i] = FloatToHalf_native(src[i]);
}
__attribute__((noinline)) static void batch_h2f_upstream(float* __restrict dst, const half* __restrict src, size_t n) {
  for (size_t i = 0; i < n; ++i) dst[i] = HalfToFloat(src[i]);
}
__attribute__((noinline)) static void batch_h2f_native(float* __restrict dst, const half* __restrict src, size_t n) {
  for (size_t i = 0; i < n; ++i) dst[i] = HalfToFloat_native(src[i]);
}

static double now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int cmp_double(const void* a, const void* b) {
  double da = *(const double*)a;
  double db = *(const double*)b;
  return (da > db) - (da < db);
}

int main(void) {
  /* 1. Exhaustive 2^16 HalfToFloat 4-way parity (upstream == native == rattle-base == rattle-opt) */
  uint16_t all_h[65536];
  uint32_t rb_f[65536], ro_f[65536];
  for (uint32_t i = 0; i < 65536u; ++i) all_h[i] = (uint16_t)i;
  clblast_f16_to_f32_base(all_h, 65536, rb_f, 65536);
  clblast_f16_to_f32_opt(all_h, 65536, ro_f, 65536);
  uint64_t h2f_err = 0;
  for (uint32_t i = 0; i < 65536u; ++i) {
    uint32_t up = f32_to_u32(HalfToFloat((half)i));
    uint32_t nat = f32_to_u32(HalfToFloat_native((half)i));
    if (up != nat || up != rb_f[i] || up != ro_f[i]) h2f_err++;
  }
  printf("FFI parity HalfToFloat (all 65536): errors=%llu\n", (unsigned long long)h2f_err);
  if (h2f_err != 0) return 1;

  /* 2. Exhaustive 2^32 FloatToHalf 3-way parity (native == rattle-base == rattle-opt)
        and 0-bit diff vs upstream on all 4,278,190,082 non-NaNs + all 8,388,608 qNaNs */
  const size_t CHUNK = 65536;
  uint32_t* c_in = (uint32_t*)malloc(CHUNK * sizeof(uint32_t));
  uint16_t* c_rb = (uint16_t*)malloc(CHUNK * sizeof(uint16_t));
  uint16_t* c_ro = (uint16_t*)malloc(CHUNK * sizeof(uint16_t));
  uint64_t f2h_ffi_err = 0, f2h_non_nan_err = 0, f2h_bad_nan = 0, up_corrupted = 0;
  for (uint64_t base = 0; base < (1ull << 32); base += CHUNK) {
    for (size_t i = 0; i < CHUNK; ++i) c_in[i] = (uint32_t)(base + i);
    clblast_f32_to_f16_base(c_in, CHUNK, c_rb, CHUNK);
    clblast_f32_to_f16_opt(c_in, CHUNK, c_ro, CHUNK);
    for (size_t i = 0; i < CHUNK; ++i) {
      uint32_t u = c_in[i];
      float f = u32_to_f32(u);
      uint16_t nat = FloatToHalf_native(f);
      uint16_t up = FloatToHalf(f);
      if (nat != c_rb[i] || nat != c_ro[i]) f2h_ffi_err++;
      if ((u & 0x7FFFFFFFu) > 0x7F800000u) {
        if ((up & 0x7FFFu) == 0x7C00u) up_corrupted++;
        if ((nat & 0x7FFFu) <= 0x7C00u) f2h_bad_nan++;
      } else {
        if (nat != up) f2h_non_nan_err++;
      }
    }
  }
  free(c_in); free(c_rb); free(c_ro);
  printf("FFI parity FloatToHalf (all 2^32): ffi_err=%llu non_nan_err=%llu bad_nan=%llu upstream_corrupted=%llu\n",
         (unsigned long long)f2h_ffi_err, (unsigned long long)f2h_non_nan_err,
         (unsigned long long)f2h_bad_nan, (unsigned long long)up_corrupted);
  if (f2h_ffi_err != 0 || f2h_non_nan_err != 0 || f2h_bad_nan != 0) return 1;

  /* 3. 4-arm pinned CPU-0 benchmark (N=65536, 31 rounds) */
  const size_t N = 65536;
  const int ROUNDS = 31;
  float* fsrc = (float*)malloc(N * sizeof(float));
  uint32_t* usrc = (uint32_t*)malloc(N * sizeof(uint32_t));
  half* hdst = (half*)malloc(N * sizeof(half));
  half* hsrc = (half*)malloc(N * sizeof(half));
  float* fdst = (float*)malloc(N * sizeof(float));
  uint32_t* udst = (uint32_t*)malloc(N * sizeof(uint32_t));
  uint32_t rng = 0x12345678u;
  for (size_t i = 0; i < N; ++i) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    uint32_t mode = rng & 7u;
    float v;
    if (mode < 4) v = ((float)(int32_t)(rng & 0xFFFFu) - 32768.0f) * (10.0f / 32768.0f);
    else if (mode == 4) v = u32_to_f32((rng & 0x80000000u) | ((103u + (rng % 10u)) << 23) | (rng & 0x7FFFFFu));
    else if (mode == 5) v = u32_to_f32((rng & 0x80000000u) | ((rng % 103u) << 23) | (rng & 0x7FFFFFu));
    else if (mode == 6) v = u32_to_f32((rng & 0x80000000u) | ((143u + (rng % 112u)) << 23) | (rng & 0x7FFFFFu));
    else v = u32_to_f32((rng & 0x80000000u) | 0x7F800000u | (rng & 0x7FFFFFu));
    fsrc[i] = v;
    usrc[i] = f32_to_u32(v);
    hsrc[i] = (half)(rng & 0xFFFFu);
  }

  double f2h_up[31], f2h_nat[31], f2h_rb[31], f2h_ro[31];
  double h2f_up[31], h2f_nat[31], h2f_rb[31], h2f_ro[31];
  volatile uint32_t sink = 0;
  for (int w = 0; w < 5; ++w) {
    batch_f2h_upstream(hdst, fsrc, N); sink += hdst[0];
    batch_f2h_native(hdst, fsrc, N); sink += hdst[0];
    clblast_f32_to_f16_base(usrc, N, hdst, N); sink += hdst[0];
    clblast_f32_to_f16_opt(usrc, N, hdst, N); sink += hdst[0];
    batch_h2f_upstream(fdst, hsrc, N); sink += f32_to_u32(fdst[0]);
    batch_h2f_native(fdst, hsrc, N); sink += f32_to_u32(fdst[0]);
    clblast_f16_to_f32_base(hsrc, N, udst, N); sink += udst[0];
    clblast_f16_to_f32_opt(hsrc, N, udst, N); sink += udst[0];
  }
  for (int r = 0; r < ROUNDS; ++r) {
    double t0;
    t0 = now_ns(); batch_f2h_upstream(hdst, fsrc, N); f2h_up[r] = now_ns() - t0; sink += hdst[r];
    t0 = now_ns(); batch_f2h_native(hdst, fsrc, N); f2h_nat[r] = now_ns() - t0; sink += hdst[r];
    t0 = now_ns(); clblast_f32_to_f16_base(usrc, N, hdst, N); f2h_rb[r] = now_ns() - t0; sink += hdst[r];
    t0 = now_ns(); clblast_f32_to_f16_opt(usrc, N, hdst, N); f2h_ro[r] = now_ns() - t0; sink += hdst[r];

    t0 = now_ns(); batch_h2f_upstream(fdst, hsrc, N); h2f_up[r] = now_ns() - t0; sink += f32_to_u32(fdst[r]);
    t0 = now_ns(); batch_h2f_native(fdst, hsrc, N); h2f_nat[r] = now_ns() - t0; sink += f32_to_u32(fdst[r]);
    t0 = now_ns(); clblast_f16_to_f32_base(hsrc, N, udst, N); h2f_rb[r] = now_ns() - t0; sink += udst[r];
    t0 = now_ns(); clblast_f16_to_f32_opt(hsrc, N, udst, N); h2f_ro[r] = now_ns() - t0; sink += udst[r];
  }
  qsort(f2h_up, ROUNDS, sizeof(double), cmp_double);
  qsort(f2h_nat, ROUNDS, sizeof(double), cmp_double);
  qsort(f2h_rb, ROUNDS, sizeof(double), cmp_double);
  qsort(f2h_ro, ROUNDS, sizeof(double), cmp_double);
  qsort(h2f_up, ROUNDS, sizeof(double), cmp_double);
  qsort(h2f_nat, ROUNDS, sizeof(double), cmp_double);
  qsort(h2f_rb, ROUNDS, sizeof(double), cmp_double);
  qsort(h2f_ro, ROUNDS, sizeof(double), cmp_double);

  int m = ROUNDS / 2;
  printf("4-arm F2H (N=%zu, median us): upstream=%.2f, native=%.2f (%.2fx), rattle-base=%.2f (%.2fx), rattle-opt=%.2f (%.2fx)\n",
         N, f2h_up[m]/1e3, f2h_nat[m]/1e3, f2h_up[m]/f2h_nat[m],
         f2h_rb[m]/1e3, f2h_up[m]/f2h_rb[m], f2h_ro[m]/1e3, f2h_up[m]/f2h_ro[m]);
  printf("4-arm H2F (N=%zu, median us): upstream=%.2f, native=%.2f (%.2fx), rattle-base=%.2f (%.2fx), rattle-opt=%.2f (%.2fx)\n",
         N, h2f_up[m]/1e3, h2f_nat[m]/1e3, h2f_up[m]/h2f_nat[m],
         h2f_rb[m]/1e3, h2f_up[m]/h2f_rb[m], h2f_ro[m]/1e3, h2f_up[m]/h2f_ro[m]);
  (void)sink;
  free(fsrc); free(usrc); free(hdst); free(hsrc); free(fdst); free(udst);
  return 0;
}
