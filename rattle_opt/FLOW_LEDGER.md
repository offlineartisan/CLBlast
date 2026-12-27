# Flow Ledger: `CNugteren/CLBlast`

## 1. Upstream Rules & Governance
- **Upstream:** `CNugteren/CLBlast` (`master` @ `e040b54`)
- **License:** Apache-2.0 (permissive root `LICENSE` and `include/clblast_half.h`). Safe to publish sanitized `rattle-opt` on fork.
- **AI policy:** None stated (`CONTRIBUTING.md` welcomes PRs with unit tests, `.clang-format` compliance, targeting `master`).
- **Issue-first rule:** None.
- **Open overlapping PRs:** None (`#674`, `#559`, `#512` do not touch `include/clblast_half.h`).

## 2. Reproduced Defect (_Red_ on Unmodified `upstream/master` `e040b54`)
- `clblast_test_half` run against unmodified `include/clblast_half.h`:
  ```
  * Testing clblast_half.h FloatToHalf and HalfToFloat conversions
  * ERROR: FloatToHalf(NaN 0x7f800001) = 0x7c00 (corrupted to non-NaN or wrong sign)
  ...
      0 test group(s) passed, 16382 error(s)
  EXIT_CODE=1
  ```
- Exhaustive `2^32` float32 scan confirmed all **16,382** NaNs in `0x7f800001..0x7f801fff` and `0xff800001..0xff801fff` map to `0x7c00` (`+Inf`) or `0xfc00` (`-Inf`) on unmodified upstream.

## 3. Proved Rattle Kernels (`rattle_opt/`, x86-64 Linux, `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`)
- **Crates:** `//base:clblast_base`, `//opt:clblast_opt`, `//:clblast_bridge` -> `//:libclblast_rattle.so`, depending on `@rattle_dsp_proofs//dsp_core`.
- **Universal theorems (`base/specs/Properties.antt`, 0 axioms):**
  - `f32_to_f16_bounded`, `f32_to_f16_nan_never_inf` (every float32 NaN maps to quiet fp16 NaN in `[0x7E00, 0x7FFF]` with sign preserved, never `±Inf`), `f16_subnormal_norm_spec`, `f16_to_f32_bounded`, `f16_to_f32_roundtrip_normal`, `f16_to_f32_roundtrip_zero_inf_qnan`.
- **Proved SIMD parity (`opt/src/lib.rt`):** 8-wide AVX2 `float_bits_to_half_u32x8` (`vpsrlvd`/`vpblendvb`) and `half_to_float_bits_u16x8` (4-step branchless subnormal normalization) prove 0-bit lane-for-lane equivalence with `clblast_base`.
- **Checks:**
  - `bazel test --nocache_test_results @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...`: 3/3 PASSED.
  - `bazel build //:clblast_bridge //:libclblast_rattle.so`: PASSED.
  - `dup_scan.py --min 2 --extra rattle_opt`: 0 duplicates of `dsp_core`.
  - Axiom grep: 0 axioms, 0 `proved = False`.
  - `objdump -d libclblast_rattle.so`: AVX2 `ymm` instructions emitted; `0` `ud2` traps in exported kernels.
  - **Rattle planted-bug check:** Mutating `0x7E00` -> `0x7C00` in `opt/src/lib.rt` caused `//opt:clblast_opt_test` to fail proof checking (`32256` expected vs `31744` found); restoring returned PASS.

## 4. Exhaustive Parity & 4-Arm Pinned CPU-0 Benchmarks
- **Hardware / OS:** AMD Ryzen 9 7900X3D (x86-64 Linux), pinned `taskset -c 0`, 31 rounds after 5 warmup rounds, N = 65,536 elements (mixed all float32 regimes: normal, subnormal, underflow, overflow, Inf, NaN; uniform 16-bit fp16 inputs).
- **Exhaustive parity (`test_rattle_ffi.c`):**
  - `HalfToFloat` (all `65,536` inputs): `upstream == native == rattle-base == rattle-opt` -> `0` diffs.
  - `FloatToHalf` (all `4,294,967,296` inputs): `native == rattle-base == rattle-opt` -> `0` diffs; `native == upstream` on all `4,278,190,082` non-NaN inputs and all `8,388,608` quiet NaNs -> `0` diffs; all `16,777,214` NaNs map to quiet fp16 NaNs (`0` corrupted to `±Inf`, vs `16,382` corrupted on upstream).
  - All 4 IEEE-754 rounding modes (`FE_TONEAREST`, `FE_TOWARDZERO`, `FE_UPWARD`, `FE_DOWNWARD`): `0` diffs across all `65,536` `HalfToFloat` inputs and all `FloatToHalf` boundary probes.

| Compiler & Flags | Kernel (N=65,536 mixed) | `upstream-shipped` | `native-backport` | `rattle-base` FFI | `rattle-opt` FFI |
|---|---|---|---|---|---|
| GCC 16.2.1 `-O2 -std=c99` (default) | `FloatToHalf` | 48.47 us | 46.90 us (1.03x) | 33.71 us (1.44x) | 24.92 us (1.95x) |
| GCC 16.2.1 `-O2 -std=c99` (default) | `HalfToFloat` | 63.14 us | 31.45 us (2.01x) | 69.99 us (0.90x) | 41.09 us (1.54x) |
| Clang 23.1.5 `-O2 -std=c99` (default) | `FloatToHalf` | 43.87 us | 37.92 us (1.16x) | 32.52 us (1.35x) | 22.66 us (1.94x) |
| Clang 23.1.5 `-O2 -std=c99` (default) | `HalfToFloat` | 54.74 us | 28.45 us (1.92x) | 67.81 us (0.81x) | 37.56 us (1.46x) |
| GCC 16.2.1 `-O2 -march=native -std=c99` | `FloatToHalf` | 58.57 us | 13.87 us (4.22x) | 36.05 us (1.62x) | 27.42 us (2.14x) |
| GCC 16.2.1 `-O2 -march=native -std=c99` | `HalfToFloat` | 70.97 us | 13.74 us (5.17x) | 76.38 us (0.93x) | 46.98 us (1.51x) |
| Clang 23.1.5 `-O2 -march=native -std=c99` | `FloatToHalf` | 26.50 us | 8.75 us (3.03x) | 25.43 us (1.04x) | 16.23 us (1.63x) |
| Clang 23.1.5 `-O2 -march=native -std=c99` | `HalfToFloat` | 68.40 us | 8.10 us (8.45x) | 54.25 us (1.26x) | 27.47 us (2.49x) |

- **Scalar / non-inlined calls (no SIMD vectorization, L1-warm LUT):**
  - `FloatToHalf` (mixed, N=65,536 scalar calls): GCC `-O2` 90.61 -> 127.38 us (0.71x), Clang `-O2` 78.04 -> 114.50 us (0.68x).
  - `HalfToFloat` (all, N=65,536 scalar calls): GCC `-O2` 79.60 -> 105.15 us (0.76x), Clang `-O2` 156.05 -> 156.04 us (1.00x).

## 5. Native Backport Verification (`fix/clblast-half-nan-branchless`)
- **Complete cost (minimal linked C99 program calling both functions, GCC `-O2`):**
  - Linked `size`: `text` 11,505 B -> 1,500 B (**-10,005 B, -87%**; eliminates 10,112 B of static LUTs per TU).
  - Stack frame (`-fstack-usage`): `8` bytes static before and after (`0` B change).
  - Runtime helpers (`nm -u` diff): identical (`0` new symbols).
  - Diff size: `-68` net lines (`+255 / -323`, including 199-line unit test `test/correctness/misc/half.cpp`).
- **Native planted-bug check:** 9/9 mutations (`min_normal_thresh`, `overflow_thresh`, `nan_thresh`, `nan_quiet_bit`, `subnormal_scale_exp`, `normal_rebias`, `h2f_subnormal_scale`, `h2f_inf_thresh`, `h2f_exp_rebias`) caught (`RED`) by `clblast_test_half`.
- **Sanitizers & warnings:** GCC 16 & Clang 23 `-std=c99 -O2 -Wall -Wextra -Wpedantic -Werror`, `-std=c++11 -O2 -Wall -Wextra -Wpedantic -Werror`, ASan+UBSan, `clang-format --dry-run --Werror`, and `clang-tidy --checks="-*,performance-*,-performance-enum-size" --warnings-as-errors="*"` all clean (`0` errors, `0` warnings).
- **Cross-arch emulation:** `zig c++ -target aarch64-linux-musl -std=c++11 -O2` (default FP contraction and `-ffp-contract=off`) passed under `qemu-aarch64-static`.

## 6. Cleanroom `dsp_core` Proof Candidates
- `f32_bits_to_f16_spec` / `f16_to_f32_spec` (IEEE-754 binary32 <-> binary16 bit-level conversion specs, `f32_to_f16_nan_never_inf`, 4-step integer subnormal normalization `f16_subnormal_norm_spec`, and `f16_to_f32_roundtrip_*` theorems) — original Regime A integer proofs under Apache-2.0, cleanroom-compatible for `dsp_core`.
