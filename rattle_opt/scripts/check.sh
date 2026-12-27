#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$DIR"

export RATTLE_BAZEL_DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

bazel test --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=2 --nocache_test_results //base/... //opt/...
bazel build --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=2 //:brush_bridge //:libbrush_rattle.so

python3 ${RATTLE_DSP:-$HOME/rattle}/docs/dsp/tools/dup_scan.py --min 2 --extra "$DIR"

mkdir -p build
cp -f bazel-bin/libbrush_rattle.so build/
cc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra \
  -Iinclude harness/bench_rattle_ffi.c \
  -Lbuild -Wl,-rpath,"$DIR/build" -lbrush_rattle -lm \
  -o build/bench_rattle_ffi
taskset -c 0 ./build/bench_rattle_ffi
