# Implementation Plan: Vulkan Ray Query Backend and Runtime Backend Switching

**Branch**: `002-vulkan-ray-query-backend` (feature id; work currently on `main`, no git branch
created) | **Date**: 2026-11-18 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/002-vulkan-ray-query-backend/spec.md`

## Summary

Add a second `Renderer` implementation, `VulkanRayQueryRenderer`, that traces one primary ray
per pixel from a compute shader with `VK_KHR_ray_query` and writes the same flat world-space
normal into the same RGBA32F output buffer as the RT pipeline backend. To keep the two backends
byte-for-byte comparable, everything they share moves from `render/vulkan_rt/` into
`render/vulkan_common/`: logical-device creation, the per-object BLAS / TLAS builder, the frame
targets (output, readback, uniform buffer, timestamp pool), the `RtFrameUniforms` layout, and a
`VulkanRendererBase` that implements `addObject` / `render` with a single virtual hook for the
ray dispatch (`traceRaysKHR` vs `dispatch`). Timestamps wrap only that hook, so the measurement
scope is identical by construction (constitution IV). A pure CPU backend registry
(`render/backend_registry.hpp`) lists the two backends with their requirements, evaluates them
against the chosen `DeviceInfo`, and picks the startup backend; the app gains a blocking
`switchBackend()` that destroys the renderer, creates the new one, re-adds all scene objects,
resets the stats and restores the previous backend on failure. The Stats panel gets radio
buttons for the backends (unsupported ones disabled with the reason), a `--backend` CLI option
selects the startup backend for scripted runs, and `tests/compare_frames.py` compares two frame
dumps against the spec's pixel tolerance. Details: [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23, GCC 15.2 (unchanged)

**Primary Dependencies**: unchanged (Vulkan SDK 1.4.363.1 with `glslc`, GLFW, Dear ImGui
docking, VMA, glm, rapidobj, NFD, Catch2); the comparison script uses Python 3 standard library
only

**Storage**: N/A

**Testing**: Catch2 via `ctest` for the backend registry, startup policy and backend-id parsing;
`compare_frames.py --self-test` registered in CTest (no GPU); GPU behaviour validated with
scripted dumps per [quickstart.md](quickstart.md)

**Target Platform**: Linux, discrete GPU with `VK_KHR_ray_query` and/or
`VK_KHR_ray_tracing_pipeline` (dev machine RX 6800M / RADV supports both)

**Project Type**: desktop application (existing single CMake project)

**Performance Goals**: switch on a 1M-triangle scene ≤ 5 s (SC-002); no other targets

**Constraints**: same RGBA32F buffer path and same `RtFrameUniforms` for both backends; GPU time
covers only the ray dispatch for both; no Vulkan types in shared headers; the switch may block
the main loop (spec clarification); one `VkInstance`, each renderer its own `VkDevice`

**Scale/Scope**: 2 backends, 1 new shader, ~12 new/moved source files, 3 new test files, 1 script

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | Same toolchain, warnings as errors, `std::expected` for the switch failures; clang-format/tidy gates kept. |
| II. Backend Isolation | PASS | New backend in `src/render/vulkan_rq/` behind the unchanged `Renderer` interface; public header exposes `requirements()` + factory only. Shared Vulkan code lives in `render/vulkan_common` (layout rule, constitution v1.2.1) and is reachable only through internal headers. The backend registry and startup policy are plain types in `src/render/`. Both backends are constructible for the chosen device and destroyable / re-creatable at runtime — exercised by the switch. |
| III. Renderer / Viewport Decoupling | PASS | Frame contract untouched: both backends inherit the same output buffer → readback → `FrameView` path from `VulkanRendererBase`; the viewport is not changed. |
| IV. Measurable Performance | PASS | `VulkanRendererBase::render` writes the two timestamps around the virtual `recordDispatch()` only; `traceRaysKHR` and `dispatch` are the only commands inside. Same units, same label; stats reset on switch so samples are never mixed. The shared base guarantees that any later change to the scope applies to all Vulkan backends at once. |
| V. Normalized Scene Model | PASS | Scene unchanged; the switch re-adds objects with their stored placement. |
| VI. Device Policy | PASS | Device choice stays automatic: first backend in list order with a selectable discrete GPU (FR-014), computed by pure `chooseStartupBackend()` over `evaluateDevices` results; per-backend support reasons from pure `evaluateBackends()`. Unit tested. |
| VII. Dependency Discipline | PASS | No new submodules or system packages; new shader compiled at build time. Python 3 for the comparison script is a dev-time tool, not a build dependency (see Complexity #1). |
| VIII. CPU-Logic Unit Testing | PASS | Catch2 tests for `evaluateBackends`, `chooseStartupBackend`, `parseBackendId`; comparison script self-test in CTest; GPU paths validated with scripted dumps. |
| Tech stack & layout | PASS | New dirs `src/render/vulkan_rq/`, `shaders/rq_normals/`, `shaders/common/`; shared Vulkan helpers under `render/vulkan_common/`. |

**Gate result**: PASS (one note in Complexity Tracking).

**Post-design re-check (after Phase 1)**: PASS. Contracts keep `vk::` types out of
`backend_registry.hpp`, `renderer.hpp`, the UI and app headers; `VulkanRendererBase` and the
moved helpers are internal to the Vulkan directories; the compute shader shares
`rt_uniforms.glsl` with the RT pipeline shaders so the uniform layout cannot drift.

## Project Structure

### Documentation (this feature)

```text
specs/002-vulkan-ray-query-backend/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── backend-registry.md
│   ├── vulkan-renderer-base.md
│   ├── ui.md
│   └── compare-frames.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks output (not created here)
```

### Source Code (repository root)

```text
shaders/
├── common/
│   └── rt_uniforms.glsl              # moved from rt_normals/rt_common.glsl, minus the RT-pipeline
│                                     # extension; shared by both backends
├── rt_normals/                       # RT pipeline: raygen.rgen, miss.rmiss, closest_hit.rchit
│                                     # (each declares GL_EXT_ray_tracing itself)
├── rq_normals/
│   └── normals.comp                  # NEW: ray query compute shader
└── viewport/                         # unchanged
src/
├── render/
│   ├── backend_registry.hpp/.cpp     # NEW (pure CPU): BackendId, BackendDescriptor,
│   │                                 # knownBackends(), evaluateBackends(), chooseStartupBackend(),
│   │                                 # parseBackendId()
│   ├── vulkan_common/
│   │   ├── vulkan_device.hpp/.cpp    # NEW: logical device + queue + VMA + command pool + timestamp
│   │   │                             # props, created from a DeviceSpec (extensions, feature chain)
│   │   ├── scene_accel.hpp/.cpp      # MOVED from vulkan_rt/acceleration_structures.*
│   │   ├── frame_targets.hpp/.cpp    # MOVED from vulkan_rt/ (RtFrameUniforms lives here)
│   │   └── vulkan_renderer_base.hpp/.cpp  # NEW: Renderer impl with virtual recordDispatch()
│   ├── vulkan_rt/
│   │   ├── vulkan_rt_renderer.hpp/.cpp   # now derives from VulkanRendererBase
│   │   └── rt_pipeline.hpp/.cpp          # unchanged (uses the moved FrameTargets uniform buffer)
│   └── vulkan_rq/
│       ├── vulkan_rq_renderer.hpp/.cpp   # NEW: requirements(), createVulkanRqRenderer()
│       └── rq_pipeline.hpp/.cpp          # NEW: compute pipeline + descriptor set
├── ui/
│   ├── main_window.hpp/.cpp          # backend selector in Stats, "Switching…" overlay
│   └── messages.*                    # unchanged
└── app/
    ├── main.cpp                      # --backend <id> / RTX_VIEWER_BACKEND
    ├── backends.hpp/.cpp             # NEW: createRenderer(BackendId, instance, deviceId)
    └── application.hpp/.cpp          # startup backend policy, State::Switching, switchBackend()
tests/
├── compare_frames.py                 # NEW: PPM comparison with tolerance; --self-test
├── unit/
│   └── backend_registry_tests.cpp    # NEW
└── CMakeLists.txt                    # + compare_frames self-test as a CTest test
```

**Structure Decision**: keep the single CMake project. `rtx_vulkan_common` grows by the moved
and new shared files (`vulkan_device`, `scene_accel`, `frame_targets`, `vulkan_renderer_base`)
plus the `shaders/common` include directory for the embedded shaders; a new `rtx_vulkan_rq`
library mirrors `rtx_vulkan_rt`; `rtx_render_api` gains `backend_registry.cpp`; the executable
links both backends and the new `app/backends.cpp` factory.

## Complexity Tracking

**Implementation note (T031)**: no constitution deviation was needed. The shared Vulkan
helpers (`VulkanDevice`, `SceneAccel`, `FrameTargets`, `VulkanRendererBase`) live under
`render/vulkan_common` as allowed by constitution v1.2.1; the refactored RT pipeline backend
produces a bit-identical frame (validation.md). Two extra debug hooks were added for scripted
validation (`RTX_VIEWER_SWITCH_TEST`, `RTX_VIEWER_LOG_STATS`), documented in README.md.

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| #1 Python 3 used by `tests/compare_frames.py` (not listed as a dependency in VII) | The spec requires a scripted image comparison (FR-016b); Python's standard library reads PPM and does the arithmetic in 40 lines, and it is present on every Linux dev machine. It is a developer-time validation tool: the build and the application do not need it, and the CTest entry is skipped when `python3` is absent. | A C++ comparison tool would need a new CMake target and more code for the same one-off check; listing Python in the constitution is unnecessary because nothing shipped depends on it. |
