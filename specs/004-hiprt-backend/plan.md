# Implementation Plan: HIPRT Backend

**Branch**: `004-hiprt-backend` | **Date**: 2026-11-19 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/004-hiprt-backend/spec.md`

## Summary

Add HIPRT 3.2.0 as the third `Renderer` implementation. The library is built from the new
`third_party/HIPRT` submodule by our own static target (HIPRT + its bundled Orochi/hipew
loader), with the HIPRT source root and the HIP library directory baked in at configure time so
the viewer runs from the build tree without environment variables. The backend lives in
`src/render/hiprt/`: it enumerates HIP devices into the common `DeviceInfo` (PCI identity →
same-GPU default as the Vulkan backends), compiles one embedded HIP trace kernel through
`hiprtBuildTraceKernels` with the kernel cache next to the executable, builds high-quality
geometries and a scene per `addObject`, renders a flat world-space-normal RGBA32F frame with the
same ray and normal math as the GLSL shaders, measures the launch with HIP events and hands the
frame through the CPU path. The pure registry is generalised to per-backend device lists so
availability, startup choice and switching work for a backend whose devices come from another
API, and `--backend hiprt` joins the CLI. The whole backend sits behind `RTX_ENABLE_HIPRT`
(default ON) and automatic HIP detection; without HIP the project builds and tests unchanged.
Details: [research.md](research.md), [data-model.md](data-model.md), [contracts/](contracts/),
[quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23 (project), C++17 for the HIPRT/Orochi third-party sources; HIP C++
(hiprtc, C++17) for the trace kernel compiled at run time; GCC 15.2

**Primary Dependencies**: HIPRT 3.2.0 (`0629d08`) as submodule with bundled Orochi + hipew;
ROCm/HIP 7.16 (TheRock tarball) at run time only — `libamdhip64.so`, `libhiprtc.so`; no HIP
headers or `hipcc` at build time

**Storage**: kernel cache directory `build/<preset>/src/hiprt_cache` (HIPRT-managed files)

**Testing**: Catch2 via `ctest` for the registry generalisation (`BackendDeviceList`,
`evaluateBackends`, `chooseStartupBackend`, 2-or-3 backends), `describeHipDevice`,
`frameMatrix`; GPU behaviour by scripted dumps (`compare_frames.py`), switch and stats hooks

**Target Platform**: Linux, dev machine RX 6800M (gfx1031) + Renoir iGPU visible to both APIs

**Project Type**: desktop application (existing CMake project)

**Performance Goals**: HIPRT ready ≤ 3 s with a warm cache, ≤ 90 s cold (SC-002); image within
tolerance (SC-001); trace time stable ±10 % (SC-004)

**Constraints**: no HIP/HIPRT/Orochi types outside `src/render/hiprt/*.cpp`; measured scope =
kernel launch only; frame RGBA32F through CPU; blocking compile with one overlay frame first;
binary not relocatable (clarified); unit tests run without ROCm

**Scale/Scope**: 3 backends, 1 kernel, ~6 new files, ~8 edited files, 1 new submodule

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | Project code C++23 with the existing warning/tidy gates; HIPRT and Orochi compiled as third-party with `-w`; failures (`HIP runtime not found`, compile errors, OOM on add) are `std::expected` with a new `ErrorCode::Hip`. |
| II. Backend Isolation | PASS | `HiprtRenderer` implements `Renderer`; its public header (contracts/hiprt-backend.md) has no HIP types; the isolation check gains `hip*`/`hiprt*`/`oro*` patterns. Shared code changes are backend-neutral: per-backend device lists in the registry, a `Hip` capability bit and `preparationText` in the descriptor. Image definition unchanged (research R9). |
| III. Renderer / Viewport Decoupling | PASS | Frame = device `float4` buffer → `oroMemcpyDtoH` into a host vector → unchanged viewport upload; no shared GPU resources, no images. |
| IV. Measurable Performance | PASS | HIP events bracket only the kernel launch; uploads, readback, BVH builds and kernel compilation are outside; same ms unit and label (research R10). No change to the Vulkan scope. |
| V. Normalized Scene Model | PASS | Scene untouched; the backend consumes `Mesh` + placement like the others. |
| VI. Device Policy | PASS | HIPRT reports its own device list; integrated HIP devices are listed disabled; filtering is the pure `evaluateDevices` with a new capability bit (unit tested). |
| VII. Dependency Discipline | PASS | HIPRT is an approved submodule (Orochi is vendored inside it); ROCm/HIP is the approved system dependency, detected by CMake with an actionable message; CMake option default ON as required; runtime kernel compilation is for HIPRT only (Vulkan shaders stay build-time SPIR-V). |
| VIII. CPU-Logic Unit Testing | PASS | New pure functions tested; tests link no HIP library and pass with HIPRT enabled or disabled. |
| Tech stack & layout | PASS | `src/render/hiprt/` as the constitution lists; kernel source under `kernels/hiprt/` (new top-level dir, parallel to `shaders/`). |

**Gate result**: PASS (no deviations).

**Post-design re-check (after Phase 1)**: PASS. The registry generalisation (research R6) keeps
every backend on the same code path; the only HIPRT-specific strings in shared code are the
descriptor data (`HIPRT`, `hiprt`, `Compiling HIPRT kernels…`), as for the Vulkan entries.

## Project Structure

### Documentation (this feature)

```text
specs/004-hiprt-backend/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── hiprt-backend.md
│   ├── registry-and-app.md
│   └── build.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks output (not created here)
```

### Source Code (repository root)

```text
cmake/
├── FindHipRuntime.cmake              # NEW: RTX_ENABLE_HIPRT, HIP root detection, status lines
└── EmbedText.cmake                   # NEW: rtx_embed_text() (kernel source → C string)
third_party/
├── HIPRT/                            # NEW submodule (3.2.0, 0629d08)
└── CMakeLists.txt                    # + rtx_hiprt_lib (HIPRT + Orochi + hipew, static, -w)
kernels/hiprt/
└── normals.h                         # NEW: HIP trace kernel (primary rays, flat world normal)
src/
├── core/error.hpp                    # + ErrorCode::Hip
├── render/
│   ├── device_info.hpp               # + DeviceCapabilities::Hip
│   ├── device_selection.cpp          # + capability name "HIP device"
│   ├── backend_registry.hpp/.cpp     # + BackendId::Hiprt (RTX_HAVE_HIPRT), preparationText,
│   │                                 #   BackendDeviceList, evaluateBackends/chooseStartupBackend
│   │                                 #   over per-backend lists
│   └── hiprt/
│       ├── support.hpp/.cpp          # NEW (rtx_hiprt_support, pure): describeHipDevice, frameMatrix
│       ├── hiprt_renderer.hpp        # NEW public header (no HIP types)
│       ├── hiprt_renderer.cpp        # NEW: HiprtRenderer (context, kernel, scene, render, timing)
│       ├── hip_runtime.hpp/.cpp      # NEW (internal): runtime loading, device enumeration, error text
│       └── hiprt_internal.hpp        # NEW (internal): HIP/HIPRT/Orochi includes, RTX_HIP_TRY helpers
├── app/
│   ├── backends.hpp/.cpp             # enumerateBackendDeviceLists(), HIPRT factory case
│   └── application.hpp/.cpp          # deviceLists_, availability from lists, overlay text,
│                                     # SWITCH_TEST cycling, HIP device log lines
└── CMakeLists.txt                    # rtx_hiprt_support, rtx_hiprt (conditional), RTX_HAVE_HIPRT,
                                      # BUILD_RPATH, kernel embedding
tests/
├── isolation_check.cmake             # + hiprt headers, hip*/hiprt*/oro* patterns
├── CMakeLists.txt                    # + hiprt_support_tests.cpp, link rtx_hiprt_support
└── unit/
    ├── backend_registry_tests.cpp    # per-backend lists, kBackendCount
    └── hiprt_support_tests.cpp       # NEW: describeHipDevice, frameMatrix
README.md                             # HIPRT section: HIP_PATH, cache, --backend hiprt
```

**Structure Decision**: one new backend library `rtx_hiprt` (conditional) plus a tiny pure
library `rtx_hiprt_support` (always built, so the unit tests cover the CPU logic without ROCm);
the HIPRT third-party build is a target in `third_party/CMakeLists.txt` like ImGui, not an
`add_subdirectory` of the submodule (research R1). Kernel sources get their own top-level
`kernels/` directory to keep `shaders/` (GLSL, build-time SPIR-V) distinct from HIP code
compiled at run time.

## Complexity Tracking

No constitution violations; nothing to justify.

**Implementation note (2026-11-19)**: implemented as planned with the deviations recorded in
research.md "Implementation findings" (raw device ordinal, module ownership, dynamic traversal
stack, primary HIP context, temp-directory fallback for an unwritable cache, startup through
the switch path). Open point: FR-002 / SC-001 "no pixel beyond 8/255" fails on `lucy.obj` for
10 edge pixels (max 27/255) — intersector rounding on shared edges (CPU-verified), not an
implementation error; the rule stays strict and lucy is a recorded, explained deviation.
