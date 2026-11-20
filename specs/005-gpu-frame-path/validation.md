# Validation Record: GPU-to-GPU Frame Path

**Date**: 2026-11-20 | **Machine**: Linux (Wayland), AMD Radeon RX 6800M (RADV / Mesa 26.0.8,
ROCm/HIP 7.16 via TheRock) + Renoir iGPU, Vulkan SDK 1.4.363.1, GCC 15.2 | **Builds**: `debug`
(validation layer on) for correctness, `release` for warnings

Scenario numbers refer to [quickstart.md](quickstart.md). "Auto" runs were driven with
`--frame-path`, `--frame-sync`, `--frames-in-flight`, `RTX_VIEWER_DUMP_FRAME`,
`RTX_VIEWER_LOG_STATS`, the switch hooks and `RTX_VIEWER_INTEROP_FAIL`; "Manual" scenarios need
a person at the window.

## Automated gates

| Gate | Result |
|------|--------|
| `cmake --preset debug` / `release` build, `-Werror` | PASS, zero warnings |
| `ctest --preset debug` (new: 8 `frame_path` policy / option tests) | PASS 79/79 |
| `tests/isolation_check.cmake` (27 shared headers; fds are ints, no `Vk*` / `hip*`) | PASS |
| `format-check` | PASS |
| `tidy` | PASS |
| Validation layer during every auto run below (GPU path, pipelined, switch tests) | no warnings or errors |

## Self-checks on the dev machine (SC-006, SC-007)

| Pair | Shared buffer | Shared semaphore |
|------|---------------|------------------|
| Vulkan RT / RQ → Vulkan viewport | available (via opaque fd), ≈ 30 ms | available |
| HIPRT (HIP) → Vulkan viewport | available (via opaque fd) | **unavailable**: `hipImportExternalSemaphore(renderDone) failed: hipErrorInvalidValue` (timeline fd) / `hipErrorNotSupported` (opaque fd) |

ROCm 7.16 does not import drm-syncobj semaphore fds on Linux (neither handle type), and HIP has
no semaphore export, so for HIP → Vulkan only the shared-buffer level (with the CPU wait) can be
established on this platform. FR-003 asks for the semaphore level on both pairs; it is met for
Vulkan → Vulkan and falls back by FR-002 for HIP → Vulkan with the reason shown. Known platform
limitation, not an implementation gap.

## Image equality (SC-002; Auto)

Back-to-back dumps, `tests/compare_frames.py`, every mode against `--frame-path cpu`:

| Model | Vulkan RT gpu / fif 2 | Vulkan RQ gpu / fif 2 | HIPRT gpu (CPU wait) |
|-------|-----------------------|-----------------------|----------------------|
| `tests/data/cube.obj` | diff 0 / diff 0 | diff 0 / diff 0 | diff 0 |
| sphere, 998 000 triangles | diff 0 / diff 0 | diff 0 / diff 0 | diff 0 |
| `cube.obj` + `plane.obj` | diff 0 | diff 0 | diff 0 |

## Frame rate (SC-001; Auto, cube, camera still, 8 s, debug build)

| Backend | CPU path | GPU path (1 frame) | GPU path (2 frames in flight) | gain |
|---------|----------|--------------------|-------------------------------|------|
| Vulkan RT pipeline | 76 fps (render 9.8 ms, upload 2.5 ms) | 686 fps (render 0.27 ms) | 672 fps | 9× |
| Vulkan ray query | 76 fps | 1214 fps (render 0.20 ms) | 1218 fps | 16× |
| HIPRT | 166 fps (render 3.7 ms, upload 1.7 ms) | 964 fps (render 0.64 ms, CPU wait) | n/a (needs the semaphore) | 5.8× |

1M sphere: RT 138 → 1218 fps, RQ 136 → 1220 fps, HIPRT 148 → 478 fps. The frame rate is now
bounded by the UI/present work (~0.3 ms) and the trace time; two frames in flight add nothing
measurable here because the CPU part of a frame is already tiny.

## Trace-time scope (SC-003; Auto, 1M sphere, camera still, 12 s)

| Backend | CPU path | GPU path | GPU path, 2 frames |
|---------|----------|----------|--------------------|
| Vulkan RT pipeline | 0.281 ms | 0.222 ms (−21 %) | 0.226 ms |
| Vulkan ray query | 0.284 ms | 0.220 ms (−23 %) | 0.230 ms |
| HIPRT | 1.484 ms | 1.423 ms (−4 %) | n/a |

The measured region is unchanged in code (timestamps / events around the dispatch only; the
handover is outside it, verified by reading `vulkan_renderer_base.cpp` and
`hiprt_renderer.cpp`), but the Vulkan readings differ by more than the 5 % of SC-003: on the CPU
path the GPU idles for ~12 ms between dispatches and runs at lower clocks, on the GPU path it
stays busy and boosts. The dispatch itself is identical; the GPU clock state is not. HIPRT's
longer dispatch is less affected. Recorded as an environment effect; comparisons between
backends must be made in the same mode (the Stats panel shows the mode).

## Controls, options and fallbacks (US2; Auto)

| Check | Result |
|-------|--------|
| `--viewport-gpu "Radeon Graphics"` | `Frame path: CPU (different GPUs)`, all levels unavailable `different GPUs` |
| `--frame-path gpu --viewport-gpu "Radeon Graphics"` | exit 1, `--frame-path gpu requested but different GPUs` |
| `--frame-path cpu` | `CPU (forced by option)` |
| `--frame-sync semaphore --backend hiprt` | exit 1, `--frame-sync semaphore requested but setup failed: hipImportExternalSemaphore…` |
| `--frames-in-flight 2 --backend hiprt` | exit 1, `--frames-in-flight 2 requested but needs shared semaphore` |
| `RTX_VIEWER_INTEROP_FAIL=buffer` | both kinds `check failed: injected…`, CPU path, no error entry |
| `RTX_VIEWER_INTEROP_FAIL=semaphore` | GPU path with `sync CPU wait (check failed: injected…)` |
| `RTX_VIEWER_INTEROP_FAIL=runtime` | on frame 100: `warn: shared semaphore failed (injected…); using CPU wait`, rendering continues on the GPU path with the CPU wait |
| Required options after startup | checked once at startup; later device / backend changes fall back like `auto` (a switch to HIPRT with `--frames-in-flight 2` continues with one frame) |

Defects found and fixed during the checks: `waitForFrameReads()` waited on the current frame's
reset-but-unsubmitted fence (deadlock at the first switch) → only submitted fences are waited;
imported memory needed `VkMemoryAllocateFlagsInfo{DEVICE_ADDRESS}`; `ImportedFrame` /
`SharedFrameSet` destructors touched a destroyed device → handles reset in `destroy()`; the
viewport preferred the renderer's device *id* (a HIP ordinal for HIPRT) → mapped by PCI identity.

## Switching (US3, SC-004; Auto, 1M sphere, validation on)

| Run | Result |
|-----|--------|
| `RTX_VIEWER_SWITCH_TEST=10`, 1 frame in flight | 10 switches RT → RQ → HIPRT, no error, `Frame path` re-decided after each (GPU + semaphore for Vulkan, GPU + CPU wait for HIPRT), RSS 362 → 383 MB (+5.5 %), dump identical to the CPU dump |
| `RTX_VIEWER_SWITCH_TEST=10`, 2 frames in flight | same, RSS 362 → 380 MB, dump identical |
| `RTX_VIEWER_VIEWPORT_SWITCH_TEST=10`, 1 and 2 frames | 10 moves, `CPU (different GPUs)` on Renoir and `GPU, sync semaphore` back on the RX 6800M after each move, RSS flat (226–228 MB), dumps identical |

## Manual scenarios

| # | Mode | Result | Notes |
|---|------|--------|-------|
| 1–8 | Manual | PASS | run by the user on 2026-11-20 (after the checkbox fix e1a8ee7) |
