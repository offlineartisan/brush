# Flow Ledger: `ArthurBrussee/brush`

## Target & Policy Audit
- **Upstream:** `ArthurBrussee/brush`, base `main` @ `f0c682c` ("Skip exit handlers when a headless run ends (#586)")
- **License (root + target):** `Apache-2.0` (`LICENSE`, `Cargo.toml`, `crates/brush-serde/Cargo.toml`) — permissive, `rattle-opt` may be published on fork after sanitization.
- **AI policy:** None found (`CONTRIBUTING*`, `AGENTS.md`, `CLAUDE.md` absent).
- **Issue-first rule:** None found.
- **CLA / DCO:** None detected.
- **Templates:** No `.github/PULL_REQUEST_TEMPLATE*`.
- **CI gates (`.github/workflows/ci.yml`):** `cargo fmt --all -- --check`, `cargo clippy --locked --workspace --all-targets --all-features -- -D warnings`, `CARGO_BUILD_WARNINGS=deny`, `RUSTDOCFLAGS=-D warnings`.
- **Overlapping open PRs:** None touching `crates/brush-serde` or `quant.rs` (checked top 50 open PRs).

## Defect Found (`crates/brush-serde/src/quant.rs:53`)
- `decode_quat(value: u32)` computes `(1.0 - glam::vec3(a, b, c).length_squared()).sqrt()` with no lower clamp.
- Exhaustive count across all `1024^3 = 1,073,741,824` possible `(a, b, c)` 10-bit triples:
  **38,075,840 / 1,073,741,824 (3.55%)** produce `a^2 + b^2 + c^2 > 1.0`, yielding `NaN` in the reconstructed component.
- Concrete failing inputs: `0x0000_0000` (`largest=0, a=b=c=0 -> w=NaN`), `0x3fff_ffff` (`w=NaN`), `0x7fff_ffff` (`x=NaN`), `0xbfff_ffff` (`y=NaN`), `0xffff_ffff` (`z=NaN`).
- Fix: `(1.0 - glam::vec3(a, b, c).length_squared()).max(0.0).sqrt()`.
- Valid unit quaternions satisfy `1.0 - len_sq >= 0.0` (max `len_sq` for encoded smallest-three unit quat is `~0.752`), so clamping leaves valid inputs bit-identical (`0 ULP`).

## Rattle Proofs (`rattle_opt/`)
- **Crates:** `//base:brush_base`, `//opt:brush_opt`, `//:brush_bridge`, `//:libbrush_rattle.so`
- **Trust tier:** `#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, **0 axioms**, **0 `unsafe` blocks** (only Rust 2024 `#[unsafe(no_mangle)]` attribute on C ABI exports).
- **Reused from `@rattle_dsp_proofs//dsp_core`:** `add32`, `sub32`, `mul32`, `sqrt32_total`, `load_u32x8`, `store_f32x8`, `clane_f32`, `lane_f32`, `zero32`, `Canon`, `SimdLanes`, `IntSimdLanes` (`dup_scan.py --min 2 --extra rattle_opt`: **0 duplicates**).
- **Test verdict:** `bazel test --jobs=2 --nocache_test_results //base/... //opt/...` -> `2/2 PASSED` (`//base:brush_base_test`, `//opt:brush_opt_test`).
- **Build verdict:** `bazel build --jobs=2 //:brush_bridge //:libbrush_rattle.so` -> success.
- **Codegen check (`objdump -d build/libbrush_rattle.so`):** `0` `ud2` traps in both `brush_rattle_decode_quat_base` and `brush_rattle_decode_quat_opt`; emits `vmaxps`, `vsqrtps`, `vsqrtss`.
- **Planted-bug checks (Rattle):**
  1. Removed `.max(0.0_f32)` from `base/src/lib.rt` -> `//base:brush_base_test FAILED TO BUILD` (caught missing `max-rad` step & proof mismatch). Restored -> PASSED.
  2. Mutated `let w = if il == 0 { d } else { a };` to `else { b }` in `opt/src/lib.rt` -> `//opt:brush_opt_test FAILED TO BUILD` (`scatter_quat` returns goal rejected). Restored -> PASSED.

## Benchmarks & Parity (AMD Ryzen 9 7900X3D, x86-64 Linux, pinned CPU 0)

### 1. C FFI Batch Harness (`rattle_opt/harness/bench_rattle_ffi.c`)
- Compiler: `cc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra` + `rattle_join(o3 = True, whole_program = True)`
- Workload: `n = 100,003` packed `u32` words (9 edge cases + deterministic LCG), 30 interleaved rounds after 5 warmup rounds.
- Parity: `diff(base, opt) = 0`, `diff(nat, opt) = 0`, `up_nans = 3,521`, `opt_nans = 0`, `max_err_up = 4.581e-6`, `max_err_opt = 4.301e-6`.
| Arm | Median (us) | ns/quat | Speedup vs upstream-c |
|---|---:|---:|---:|
| `upstream-c` | 2043.0 | 20.43 | 1.00x |
| `native-submul` | 654.3 | 6.54 | 3.12x |
| `rattle-base` | 476.1 | 4.76 | 4.29x |
| `rattle-opt-avx2` | 793.2 | 7.93 | 2.58x |

### 2. Rust Microbenchmark (`rustc --edition 2024 -C opt-level=3 -C lto=thin`)
- Workload: `n = 100,000` deterministic LCG `u32` words, 40 interleaved rounds after 10 warmup rounds.
- **Batch slice loop:**
  - `orig`: `566.8 us` (`5.67 ns/q`, `1.00x`)
  - `branchless_exact` (0 ULP on non-NaN): `210.8 us` (`2.11 ns/q`, `2.69x`)
  - `branchless_submul` (`(u - 511.5) * (SQRT_2 / 1023.0)`, max err `3.986e-8` vs `7.654e-8` on valid unit-quat component range): `149.9 us` (`1.50 ns/q`, `3.78x`)
- **Single-call (`black_box` per word, matching `serde_ply` `RowVisitor`):**
  - `orig`: `5647.2 us` (`56.47 ns/q`, `1.00x`)
  - `branchless_submul`: `5334.1 us` (`53.34 ns/q`, `1.06x` — below 1.15x single-call bar, so optimization PR is NOT opened separately; bug fix PR ships alone per `BACKPORT.md` §3).

## Cleanroom `dsp_core` Candidates (permissive Apache-2.0)
- `unorm10_to_quat_comp` / `quat_brush_radicand` (midpoint-centered 10-bit smallest-three quaternion decode with clamped radicand) — candidate for `dsp_core` if reused by other Gaussian-splatting decoders.

## Native Backport Verification (`fix/decode-quat-clamp-radicand`)
- To be appended right after running red test, fix, clippy, fmt, and native planted-bug check.
