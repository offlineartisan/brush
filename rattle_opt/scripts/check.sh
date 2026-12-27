#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$DIR"

export RATTLE_BAZEL_DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

bazel test --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=2 --nocache_test_results //base/... //opt/...
bazel build --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=2 //:brush_bridge //:libbrush_rattle.so

python3 /home/offlineartisan/rattle/docs/dsp/tools/dup_scan.py --min 2 --extra "$DIR"

mkdir -p build
cp -f bazel-bin/libbrush_rattle.so build/
cc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra \
  -Iinclude harness/bench_rattle_ffi.c \
  -Lbuild -Wl,-rpath,"$DIR/build" -lbrush_rattle -lm \
  -o build/bench_rattle_ffi
taskset -c 0 ./build/bench_rattle_ffi
