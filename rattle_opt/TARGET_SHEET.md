# Target Sheet: `ArthurBrussee/brush`

## 1. Integration & Policy Rules
- **Repository:** `https://github.com/ArthurBrussee/brush`
- **Default / PR base branch:** `main` (`f0c682c`, "Skip exit handlers when a headless run ends (#586)")
- **License (root + target files):** `Apache-2.0` (`LICENSE`, `Cargo.toml` `workspace.license`, `crates/brush-serde/Cargo.toml`). Permissive — `rattle-opt` may be pushed to fork after sanitization.
- **CLA / DCO:** None detected; no `CONTRIBUTING.md` present in repo.
- **AI policy:** None present in repo (`CONTRIBUTING*`, `AGENTS.md`, `CLAUDE.md` absent).
- **Formatter / Lint / CI gates (`.github/workflows/ci.yml`):**
  - `cargo fmt --all -- --check`
  - `cargo clippy --locked --workspace --all-targets --all-features -- -D warnings`
  - `CARGO_BUILD_WARNINGS=deny`, `RUSTDOCFLAGS=-D warnings`
  - Rust edition: `2024`, CI toolchain: `1.100.0` (local host: `rustc 1.101.0`, `cargo 1.101.0`).
  - `wasm32-unknown-unknown` target check on browser crates (`brush-app`, `brush-js`).
- **Open PRs overlapping `crates/brush-serde` / `quant.rs`:** None (checked top 50 open PRs via `gh pr list`).

## 2. Target & Shipped Callers
- **Target file:** `crates/brush-serde/src/quant.rs:37-68`
- **Target function:** `pub(crate) fn decode_quat(value: u32) -> glam::Quat`
- **Shipped callers:**
  - `brush_serde::import` (`PlyFormat::SuperSplatCompressed`) -> `parse_compressed_ply` -> `RowVisitor::new(|splat: QuantSplat| ...)` -> `ply_gaussian::de_packed_quat` -> `quant::decode_quat`
- **Defects & Optimization Plan:**
  1. **Correctness bug fix (separate PR #1 per `BACKPORT.md` §3):** `decode_quat` computes `(1.0 - glam::vec3(a, b, c).length_squared()).sqrt()` with no lower clamp. Exhaustive histogram over all `1024³ = 1,073,741,824` triples shows **38,075,840 (3.55%)** produce `a² + b² + c² > 1.0`, returning `NaN` in the reconstructed component (including `0x0000_0000`, `0x3fff_ffff`, `0x7fff_ffff`, `0xbfff_ffff`, `0xffff_ffff`). Clamping `.max(0.0).sqrt()` guarantees finite output for all `2^32` `u32` inputs while preserving bit-exact output for every valid unit quaternion.
  2. **Performance + accuracy optimization (proved in `rattle_opt`, measured separately):** Replacing the runtime loop + indexed write with branchless per-slot selection (`if largest == 0 { d } else { a }`, etc.) and exact midpoint subtraction `(u as f32 - 511.5) * (f32::consts::SQRT_2 / 1023.0)` (eliminating both runtime `f32` divisions; `511.5` is exact in IEEE-754 binary32) cuts max error vs `f64` reference from `7.654e-8` to `3.986e-8` and delivers **3.78x** speedup (`5.67 ns/q -> 1.50 ns/q`) in pinned CPU-0 batch decode with baseline SSE2 auto-vectorization (and **2.69x** keeping exact `unpack_unorm` rounding).

## 3. Numerical Contract
- **Regime C** (with exact IEEE-754 binary32 Regime B parity between `brush_base` and `brush_opt`):
  - Exact midpoint formula: `unorm10_to_quat_comp(u) = (of_int binary32 (pos u) - 511.5) * (SQRT_2 / 1023.0)`
  - Clamped radicand: `max(1.0 - ((a*a + b*b) + c*c), 0.0)`
  - `brush_base` ≡ `brush_opt`: 0 ULP (`canonicalize` equality) across all `2^32` `u32` inputs.
  - Note: for the standalone bug fix (`fix/decode-quat-clamp-radicand`), valid unit quaternions (`1.0 - len_sq >= 0.0`) are 0 ULP unchanged from upstream.

## 4. Verification Coverage
- Native host: x86-64 Linux, AMD Ryzen 9 7900X3D, `rustc 1.101.0`, `cargo test -j2 -p brush-serde`, `cargo clippy -j2 -p brush-serde -- -D warnings`, `cargo fmt --check`.
- Rattle proof host: x86-64 Linux (`#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`).
- Other architectures / WASM: not run natively here.
