#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
RATTLE_DSP="${RATTLE_DSP:-$HOME/rattle}"
CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

cd "$ROOT/rattle_opt"
bazel test \
  --disk_cache="$CACHE" \
  --override_module=rattle="$RATTLE_DSP/rattle" \
  --override_module=rattle_dsp_proofs="$RATTLE_DSP/proofs" \
  --jobs=2 \
  --nocache_test_results \
  @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...

bazel build \
  --disk_cache="$CACHE" \
  --override_module=rattle="$RATTLE_DSP/rattle" \
  --override_module=rattle_dsp_proofs="$RATTLE_DSP/proofs" \
  --jobs=2 \
  //:clblast_bridge //:libclblast_rattle.so

python3 "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" --min 2 --extra "$ROOT/rattle_opt"

mkdir -p "$ROOT/rattle_opt/build"
cp "$ROOT/rattle_opt/bazel-bin/libclblast_rattle.so" "$ROOT/rattle_opt/build/"
cc -O2 -std=c99 -Wall -Wextra \
  -I"$ROOT/include" -I"$ROOT/rattle_opt/include" \
  "$ROOT/rattle_opt/harness/test_rattle_ffi.c" \
  -L"$ROOT/rattle_opt/build" -Wl,-rpath,"$ROOT/rattle_opt/build" -lclblast_rattle \
  -o "$ROOT/rattle_opt/build/test_rattle_ffi"
taskset -c 0 "$ROOT/rattle_opt/build/test_rattle_ffi"
