/* SPDX-License-Identifier: Apache-2.0
 * C ABI header for libclblast_rattle.so (proved x86-64 Linux Rattle kernels).
 */
#ifndef CLBLAST_RATTLE_H_
#define CLBLAST_RATTLE_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Preconditions: src and dst non-NULL, non-overlapping, src_len == dst_len. */
void clblast_f32_to_f16_base(const uint32_t* src_ptr, size_t src_len,
                             uint16_t* dst_ptr, size_t dst_len);

/* Preconditions: src and dst non-NULL, non-overlapping, src_len == dst_len. */
void clblast_f32_to_f16_opt(const uint32_t* src_ptr, size_t src_len,
                            uint16_t* dst_ptr, size_t dst_len);

/* Preconditions: src and dst non-NULL, non-overlapping, src_len == dst_len. */
void clblast_f16_to_f32_base(const uint16_t* src_ptr, size_t src_len,
                             uint32_t* dst_ptr, size_t dst_len);

/* Preconditions: src and dst non-NULL, non-overlapping, src_len == dst_len. */
void clblast_f16_to_f32_opt(const uint16_t* src_ptr, size_t src_len,
                            uint32_t* dst_ptr, size_t dst_len);

#ifdef __cplusplus
}
#endif

#endif /* CLBLAST_RATTLE_H_ */
