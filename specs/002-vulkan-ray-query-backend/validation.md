# Validation Record: Vulkan Ray Query Backend and Runtime Backend Switching

**Date**: 2026-11-18 | **Machine**: Linux (Wayland), AMD Radeon RX 6800M (RADV NAVI22), Vulkan
SDK 1.4.363.1, GCC 15.2 | **Builds**: `debug` (validation layer on) for correctness, `release`
for timings

Scenario numbers refer to [quickstart.md](quickstart.md). "Auto" runs were driven with
`--backend`, `RTX_VIEWER_DUMP_FRAME`, `RTX_VIEWER_SWITCH_TEST` and `RTX_VIEWER_LOG_STATS`;
"Manual" scenarios need a person at the window.

## Automated gates

| Gate | Result |
|------|--------|
| `cmake --preset debug` / `release` build, `-Werror` | PASS, zero warnings |
| `ctest --preset debug` (58 Catch2 tests incl. 11 backend-registry tests, `compare_frames_selftest`, `header_isolation`) | PASS 60/60 |
| `format-check` | PASS |
| `tidy` | PASS (third run, after fixing 12 findings) |
| Validation layer during all auto runs (both backends, 10 switches) | no warnings or errors |

## Refactor safety (Phase 2 checkpoint)

Cube frame from the feature-001 binary (commit `7bb7b4b`, built in a scratch worktree) vs the
refactored RT pipeline backend (`VulkanRendererBase`): `within_tolerance: 1.00000`,
`max_channel_diff: 0` — bit-identical.

## Image equality (SC-001, FR-002)

| Model | Size | within 2/255 | max channel diff | result |
|-------|------|--------------|------------------|--------|
| `tests/data/cube.obj` | 1198x862 | 1.00000 | 0 | PASS |
| sphere, 999 698 triangles | 1198x862 | 1.00000 | 0 | PASS |

Both backends produce identical 8-bit frames on this GPU (same acceleration structures, same
ray construction and normal math from `shaders/common/rt_uniforms.glsl`).

## Scenarios

| # | Mode | Result | Notes |
|---|------|--------|-------|
| 1 | Auto | PASS | Startup without options: `Vulkan RT pipeline` active; registry evaluates both backends as supported on the RX 6800M, both unsupported on the Renoir iGPU and llvmpipe (device policy). |
| 2 | Auto | PASS | `--backend vulkan-rq tests/data/cube.obj`: ray query active, frame identical to the RT pipeline run (table above). |
| 3 | Auto (switch path) | PASS | Scripted switches go through the same `requestedBackend` → `Switching` → `performSwitch()` path as the selector; object count unchanged (1), camera untouched, frame after the switches identical to a fresh RT-pipeline frame. Overlay frame not observed in the automated run. |
| 4 | Manual | pending | Click on the already selected backend. |
| 5 | Auto | PASS | `RTX_VIEWER_SWITCH_TEST=10` on the 1M-triangle sphere (debug build, validation on): 10 alternating switches, 0.042–0.065 s each, RSS 187 MB after every switch (no growth), no messages. SC-002 (≤ 5 s) and SC-003 met. |
| 6 | Auto | PASS | `RTX_VIEWER_LOG_STATS=1`, release, 1M sphere, camera still, 10 snapshots each: RT pipeline 0.935–1.033 ms (median ≈ 0.97 ms, spread ±5 %); ray query 0.945–1.023 ms (median ≈ 0.98 ms, spread ±4 %). Same label format and units. SC-004 met. |
| 7 | Manual | pending | Selector disabled during a load. |
| 8 | Auto | PASS | `--backend nonsense`: message `Unknown backend 'nonsense' (use vulkan-rt or vulkan-rq)`, default backend active. |
| 9 | Manual | pending | GPU with only one backend (not available on the dev machine). The registry policy is unit tested. |
| 10 | Manual | pending | Resize during a switch. |

## clang-tidy

First run: 10 findings (special members and protected virtual destructor of
`VulkanRendererBase`, optional access and else-after-return in `performSwitch`, value
parameter, `fprintf` in `main`, uninitialized `BackendDescriptor` / `BackendId` members);
second run: 2 (`std::println` may throw in `main` -> `fputs`; `StartupChoice::backend`
initializer). Third run: clean.

## Debug aids added for validation

- `--backend <id>` / `RTX_VIEWER_BACKEND` — startup backend (FR-016a).
- `RTX_VIEWER_SWITCH_TEST=<n>` — n alternating backend switches after the command-line models
  are loaded, through the selector's path; logs duration and resident memory per switch.
- `RTX_VIEWER_LOG_STATS=1` — logs every refreshed stats snapshot.
