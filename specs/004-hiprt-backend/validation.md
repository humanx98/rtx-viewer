# Validation Record: HIPRT Backend

**Date**: 2026-11-19 | **Machine**: Linux (Wayland), AMD Radeon RX 6800M (gfx1031) + Renoir iGPU
(both visible to Vulkan and HIP), ROCm/HIP 7.16 (TheRock tarball, not under /opt/rocm), Vulkan
SDK 1.4.363.1, GCC 15.2 | **HIPRT**: 3.2.0 (`0629d08`) | **Builds**: `debug` (validation layer
on) for correctness, `release` for warnings and timings

Scenario numbers refer to [quickstart.md](quickstart.md). "Auto" runs were driven with
`--backend`, `RTX_VIEWER_DUMP_FRAME`, `RTX_VIEWER_SWITCH_TEST` and `RTX_VIEWER_LOG_STATS`;
"Manual" scenarios need a person at the window.

## Automated gates

| Gate | Result |
|------|--------|
| `cmake --preset debug` / `release` build, `-Werror` (HIPRT on) | PASS, zero warnings |
| `ctest --preset debug` (new: 4 `hiprt_support` tests, registry tests over per-backend lists incl. 2 HIPRT-only cases) | PASS 71/71 |
| `ctest --preset release` with `RTX_ENABLE_HIPRT=OFF` | PASS 69/69 (the 2 HIPRT-only cases are compiled out) |
| `tests/isolation_check.cmake` (25 shared headers; `hip*`, `hiprt*`, `oro*`, `Orochi` patterns) | PASS |
| `format-check` | PASS |
| `tidy` | PASS (after fixing 12 findings in the new files) |
| Validation layer during the 9-switch run on the 1M model | no warnings or errors |
| `HIPRT backend:` configure line | `enabled (HIP runtime 7.16 at …/therock-tarball/install)` / `disabled (option RTX_ENABLE_HIPRT is OFF)` / `disabled (HIP runtime not found: …)` |

## Image equality (SC-001, FR-002; Auto)

Dumps taken back to back (same window size), compared with `tests/compare_frames.py`.

| Model | Size | vs Vulkan RT | vs Vulkan RQ | result |
|-------|------|--------------|--------------|--------|
| empty scene | 32x13 | diff 0 | — | PASS |
| `tests/data/cube.obj` | 1198x862 | diff 0 | diff 0 | PASS |
| `cube.obj` + `plane.obj` (two instances) | 1198x862 | diff 0 | — | PASS |
| sphere, 998 000 triangles | 1198x862 | within 1.00000, max 1 | within 1.00000, max 1 | PASS |
| `tests/data/lucy.obj`, 448 880 triangles | 1198x862 | within 0.99999, max 27, 10 outliers | same | **FAIL on the max criterion** |

The lucy outliers (10 of 1 032 676 pixels at 1198x862; 8 at 1597x1149) lie on shared triangle
edges. CPU verification (every outlier ray cast in double precision against all 448 880
world-space triangles, same camera and placement): all 8 rays pass within 0.0002 of a triangle
edge in barycentric coordinates; in 6 of 8 pixels HIPRT's colour is that of the exact closest
triangle and Vulkan (RADV, hardware intersection) picked the neighbouring triangle, in 2 of 8
the reverse. Example, pixel (638, 314): exact closest hit t = 3.9462725, barycentrics (0.0817,
0.9183), colour (106, 201, 229) = HIPRT; Vulkan (116, 211, 223) is the adjacent triangle. HIPRT
build flags (fast / high quality, with or without triangle pairing and spatial splits) do not
change the outlier set. The difference is intersector rounding at edges, not an implementation
error, and cannot be removed by this backend. The 99.9 %-within-2/255 part of FR-002 holds
(99.999 %); the "no pixel beyond 8/255" part does not for finely tessellated meshes. The rule
is kept strict by decision of 2026-11-19; lucy is recorded as a known, explained deviation.

## Kernel compilation and cache (US2, SC-002; Auto)

| Run | Log | Time |
|-----|-----|------|
| True cold start (`rm -rf build/debug/src/hiprt_cache`, `AMD_COMGR_CACHE=0`) | `HIPRT: compiling kernels (cache cold)…`, `kernels compiled in 0.92 s`, `Renderer started: HIPRT … in 1.550 s` | 36.4 s wall (HIPRT's BVH kernels compile at context creation before the trace kernel) |
| `hiprt_cache` deleted, HIP compiler cache kept | same lines | 1.8 s wall |
| Warm | `loading kernels from the cache…`, `loaded from cache in 0.00 s`, `Renderer started … in 0.630 s` | 1.1 s wall |
| Read-only cache directory (`chmod a-w`) | `warn: kernel cache directory … is not writable; using /tmp/rtx-viewer-hiprt-cache`, renders | — |
| Kernel with a syntax error, `--backend hiprt` | `Failed to switch to HIPRT on AMD Radeon RX 6800M: hiprtBuildTraceKernels failed: hiprt error 2` + hiprtc diagnostic, `Using Vulkan RT pipeline on … instead` | — |
| Kernel with a syntax error, in-session switch (RT → RQ → HIPRT) | failure message, previous backend (ray query) restored, dump written, exit 0 | — |

Overlay: the startup renderer is created on the second frame through the switch path, so the
`Compiling HIPRT kernels…` / `Switching to …` overlay is presented before the blocking creation
(manual scenario 2 confirms visually).

## Switching and stability (US3, SC-003, SC-004; Auto)

- `RTX_VIEWER_VALIDATION=1 RTX_VIEWER_SWITCH_TEST=9` on the 1M sphere: RT → RQ → HIPRT cycles,
  Vulkan switches 0.03–0.05 s, HIPRT switches 0.45–0.52 s (BVH build of 1M triangles), no error,
  RSS 231 MB after the first switch → 390 MB after the tenth (HIPRT's first creation adds its
  module and compiler state; between HIPRT creations ≈ 1 MB each), final dump identical to the
  plain RT dump.
- 30 HIPRT create/destroy cycles on the cube: RSS 322 → 374 MB, ≈ 1 MB per cycle after the
  first three (HIPRT-internal; see research.md).
- `RTX_VIEWER_LOG_STATS=1 --backend hiprt` on the 1M sphere, camera still, 12 s: ten readings
  `stats: HIPRT avg 2.181–2.188 ms fps 108.0` (±0.2 %, well within ±10 %).
- Trace time of the dumped frame, debug build: cube 0.55 ms, lucy 1.03 ms, 1M sphere 2.23 ms
  (HIPRT) vs 0.13 ms (Vulkan RT, same sphere).

## Machines without HIP / runtime missing (US4, SC-005, SC-006; Auto)

| Check | Result |
|-------|--------|
| `cmake --preset release -DRTX_ENABLE_HIPRT=OFF`, build, `ctest` | `disabled (option RTX_ENABLE_HIPRT is OFF)`, build clean, 69/69, `--backend hiprt` → `Unknown backend 'hiprt'`, starts on Vulkan RT |
| Scratch build with `-DHIP_PATH=<fake root with empty lib files>`, run with `LD_LIBRARY_PATH` unset | configures `enabled`, builds; at run time `HIPRT: HIP runtime not found (looked in …/fake-hip/lib)`, HIPRT listed unsupported, viewer starts on Vulkan RT |
| Real build run with `LD_LIBRARY_PATH` unset (SC-006) | HIP devices enumerated, HIPRT starts: the configure-time path is sufficient |
| Device match (FR-006) | `HIPRT device 0: AMD Radeon RX 6800M (runtime 7.16, 0000:03:00.0)`, `HIPRT device 1: AMD Radeon Graphics (… 0000:07:00.0)`; switching from the Vulkan RX 6800M lands on HIP device 0 (`HIPRT on AMD Radeon RX 6800M`); Renoir disabled with `Integrated GPU` |

## Manual scenarios

| # | Mode | Result | Notes |
|---|------|--------|-------|
| 1–7 | Manual | pending | to be run by the user before merge |
