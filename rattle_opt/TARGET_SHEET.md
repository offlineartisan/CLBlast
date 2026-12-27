# Target Sheet: `CNugteren/CLBlast`

## 1. Repository, License & Policy Rules
- **Upstream:** `CNugteren/CLBlast` (commit `e040b54`, default/PR base branch: `master`)
- **License:** Root `LICENSE` is **Apache-2.0** (permissive). Target file `include/clblast_half.h` header states: `This file is part of the CLBlast project... This file is pure C99.` (Apache-2.0). Safe to publish sanitized `rattle-opt` branch on fork.
- **AI policy:** None stated in `CONTRIBUTING.md`, `README.md`, or `.github/`. No AI ban.
- **CLA / DCO:** None detected.
- **Contributing rules (`CONTRIBUTING.md`):**
  - Contain unit test additions or modifications.
  - Follow `.clang-format` (`BasedOnStyle: Google`, `PointerAlignment: Left`, `DerivePointerAlignment: false`, `ColumnLimit: 120`).
  - Target `master` branch.
- **CI workflows (`.github/workflows/`):**
  - `build_and_test.yml`: GCC + Clang on `ubuntu-latest`, Clang on `macos-15-intel` (runs `ctest --test-dir build`), MSVC on `windows-2022`. Configures `-DTESTS=ON -DCLIENTS=ON -DSAMPLES=ON`.
  - `lint.yml`: runs `cpp-linter/cpp-linter-action@v2` with `.clang-format` (`style: 'file'`) and `.clang-tidy` (`Checks: "performance-* -performance-enum-size"`).
- **Open PRs:** `#674` (maxshift routines), `#559` (gbmv/hbmv/sbmv/tbmv buffer tests), `#512` (Navi subgroup shuffle). None touch `include/clblast_half.h`.

## 2. Target Functions, Callers & Shipped Build
- **Target file:** `include/clblast_half.h` (public installed pure-C99 header, also included by C++11 sources)
- **Target functions:** `FloatToHalf(const float value)` and `HalfToFloat(const half value)`
- **Real shipped callers:**
  - `src/utilities/utilities.cpp` (lines 38, 58, 78, 98, 118, 138, 158, 214, 333, 484, 494, 616 — scalar constants, `PopulateVector` host half buffer initialization, `AbsoluteValue`, `SquaredDifference`)
  - `samples/haxpy.c` (lines 36, 61, 64, 66–67, 92 — C99 sample initializing host `cl_half` vectors)
  - `test/test_utilities.cpp` (`FloatToHalfBuffer`, `HalfToFloatBuffer`), `test/correctness/tester.cpp`, `test/routines/levelx/*.hpp`, `test/wrapper_clblas.hpp`, `test/wrapper_cblas.hpp`
- **Shipped build flags (`CMakeLists.txt`):**
  - C++: `-std=c++11 -O2` (`-Wall -Wno-comment ...` on GCC; `-Wextra ...` on Clang)
  - C: `-O2 -std=c99`
  - MSVC: `/Ot`
  - Default CMake options: `BUILD_SHARED_LIBS=ON`, `OPENCL=ON`, `CUDA=OFF`, `TUNERS=ON`, `TESTS=OFF`, `CLIENTS=OFF`, `SAMPLES=OFF`

## 3. Confirmed Defect & Numerical Contract (`Regime A`)
- **Confirmed defect (reproduced _red_ on `upstream/master` `e040b54`):**
  - `FloatToHalf(bit_cast<float>(0x7f800001u))` returns `0x7c00` (`+Inf`), and `FloatToHalf(bit_cast<float>(0xff800001u))` returns `0xfc00` (`-Inf`).
  - Exhaustive `2^32` scan confirms **16,382** float32 signaling NaNs (`0x7f800001..0x7f801fff` and `0xff800001..0xff801fff`) are silently corrupted to `±Inf` because `(bits.i32 & 0x7FFFFF) >> 13` discards all non-zero payload bits without setting any fp16 NaN bit.
  - Secondary C++ UB: `ConversionBits` union type-punning (`bits.f32 = value; bits.i32`) violates C++ strict-aliasing / active-member rules; replaced with standard `memcpy`.
  - Secondary footprint/vectorization cost: `static const` lookup tables total **10,112 bytes** per TU (1,536 B in `FloatToHalf`, 8,576 B in `HalfToFloat`) and block auto-vectorization.
- **Locked Contract (`Regime A`, exact bit-level integer equivalence):**
  - `FloatToHalf`:
    - 0-bit difference against upstream across all `4,278,190,082` non-NaN float32 inputs (preserving CLBlast's documented truncation-toward-zero with overflow-to-infinity contract).
    - 0-bit difference across all `8,388,608` quiet float32 NaNs (`bit 22 == 1`).
    - All `16,777,214` float32 NaNs map to a quiet fp16 NaN `(sign << 15) | 0x7E00 | (mant >> 13)` (never `±Inf`, sign preserved, IEEE-754 sNaN-quieting compliant).
  - `HalfToFloat`:
    - 0-bit difference against upstream across all `65,536` fp16 inputs in all 4 IEEE-754 rounding modes (`FE_TONEAREST`, `FE_TOWARDZERO`, `FE_UPWARD`, `FE_DOWNWARD`).

## 4. Verification Matrix
- Native x86-64 Linux (AMD Ryzen 9 7900X3D):
  - Exhaustive `2^32` `FloatToHalf` + `2^16` `HalfToFloat` parity + all 4 `fesetround` modes.
  - CMake default build (`libclblast.so.1.7.0`), `TESTS=ON` (`clblast_test_half`), `SAMPLES=ON` (`haxpy.c` C99), GCC 16.2.1 & Clang 23.1.5.
  - ASan + UBSan clean (`-fsanitize=address,undefined`).
  - `clang-format --dry-run --Werror` clean.
  - Stack usage (`-fstack-usage`) and linked binary `size`/`nm` audit.
  - Emulated `aarch64-linux-musl` (`zig cc` + `qemu-aarch64-static`) exhaustive `2^16` + sampled `FloatToHalf` verification.
  - Pinned CPU-0 (`taskset -c 0`, 31 rounds) multi-arm benchmark: `upstream-shipped`, `native-backport`, `rattle-base`, `rattle-opt` at `-O2` and `-O2 -march=native` (GCC & Clang).
