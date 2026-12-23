# Implementation Plan: Windows Support

**Branch**: `006-windows-support` | **Date**: 2026-12-23 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/006-windows-support/spec.md`

## Summary

Make the project build, test and run on Windows 11 with MSVC, in three stages that each leave a
working viewer: (1) the build and both Vulkan backends, (2) the GPU frame path with Win32 handles,
(3) the HIPRT backend. What really differs between the systems is moved behind small interfaces with
one source file per platform: process information, closing a native handle, exporting and importing
Vulkan external memory and semaphores, and finding and importing through HIP. Everything else
(policy, UI, renderers, shaders, kernels, tests) stays shared. The Linux files contain the code that
exists today, moved but not redesigned. Details: [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23; Windows: MSVC 19.50+ (Visual Studio 2026), Linux: GCC 14+ / Clang 18+

**Primary Dependencies**: unchanged submodules; Vulkan SDK; on Windows
`VK_KHR_external_memory_win32`, `VK_KHR_external_semaphore_win32`, HIP 7 through Orochi / hipew

**Storage**: N/A

**Testing**: Catch2 under `ctest` on both platforms; scripted frame dumps, statistics log and switch
hooks for GPU behaviour

**Target Platform**: Windows 11 x64 and Linux x64

**Project Type**: desktop application (existing CMake project)

**Performance Goals**: GPU path at least 3 times the CPU-path frame rate on the cube (SC-005)

**Constraints**: Linux behaviour unchanged and not testable on the development machine; no operating
system headers in shared headers; no new third-party dependency

**Scale/Scope**: 2 platforms × 3 backends; 4 platform interfaces, 4 CMake modules touched

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.* (Constitution 2.0.0)

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | MSVC on Windows with `/W4` plus the counterparts of the GCC flags and `/WX`; GCC flags unchanged; third-party code stays exempt. |
| II. Backend Isolation | PASS | `SharedFrameHandle` carries `core::NativeHandle`, a plain integer type; `Vk*` and `hip*` platform code stays in the backend directories. |
| III. Renderer / Viewport Decoupling | PASS | Same shared resources, same levels; only the handle type depends on the platform. |
| IV. Measurable Performance | PASS | Timing code is not touched. |
| V. Normalized Scene Model | PASS | Not touched. |
| VI. Device Policy | PASS | Device identity gains the LUID, still plain data and unit tested. |
| VII. Dependency Discipline | PASS | No new dependency; prerequisites are checked per platform. |
| VIII. CPU-Logic Unit Testing | PASS | Existing suite runs on both platforms; new tests for identity, native handles and non-ASCII paths. |
| Platforms, layout | PASS | One source file per platform and concern, selected by CMake. |

**Post-design re-check**: PASS, no violations.

## Project Structure

### Documentation (this feature)

```text
specs/006-windows-support/
├── plan.md, research.md, data-model.md, quickstart.md
├── contracts/build.md, contracts/platform-interfaces.md
├── checklists/requirements.md
├── tasks.md
└── validation.md        # written during implementation
```

### Source Code (repository root)

```text
.gitattributes                         # NEW: line endings
cmake/
├── Toolchain.cmake                    # NEW: compiler check per platform, common Windows defines
├── Warnings.cmake                     # MSVC flag set
├── FindVulkanTools.cmake              # hints per platform; Linux packages on Linux only
├── FindHipRuntime.cmake               # library names and layout per platform
├── EmbedTextFile.cmake                # split literals (MSVC length limit)
├── QualityGates.cmake                 # install hints per platform
└── windows/utf8.manifest              # NEW: UTF-8 code page for the executables
src/
├── core/
│   ├── native_handle.hpp              # NEW: NativeHandle, closeNativeHandle, releaseImportedHandle
│   ├── process.hpp                    # NEW: executableDirectory, residentMemoryMb
│   └── platform_linux.cpp / platform_windows.cpp            # NEW
├── render/
│   ├── renderer.hpp                   # HandleKind::OpaqueWin32, NativeHandle members
│   ├── frame_path.*                   # handle kinds of the platform, their names
│   ├── device_info.hpp, device_selection.cpp                # LUID in the identity
│   ├── vulkan_common/
│   │   ├── external_handles.hpp       # NEW: export / import interface
│   │   ├── external_handles_fd.cpp / external_handles_win32.cpp   # NEW
│   │   └── interop_extensions.hpp, imported_frame.*, vk_device_query.cpp, vulkan_renderer_base.cpp
│   └── hiprt/
│       ├── hip_platform.hpp           # NEW: runtime libraries, import descriptors
│       ├── hip_platform_linux.cpp / hip_platform_windows.cpp      # NEW
│       └── hip_runtime.cpp, hiprt_renderer.cpp, support.*
├── render/vulkan_rq/rq_pipeline.*     # layout for the AMD driver on Windows (research R8)
├── scene/
│   └── obj_parse.hpp, obj_parse_linux.cpp / obj_parse_windows.cpp   # NEW (research R9)
├── viewport/vulkan/shared_frame.*
└── app/frame_path.cpp, application.cpp
tests/                                 # new cases; Python lookup per platform
```

**Structure Decision**: platform code is selected by CMake through file names with the platform or
handle type as suffix, not by `#ifdef` inside shared files. The interfaces are free functions over
plain data; no class hierarchy is needed for something fixed at build time.

**HIPRT version**: the pinned 3.2.0 on both platforms; 2.5 on Windows is only a fallback (research R10).

## Complexity Tracking

No violations.
