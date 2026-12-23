---

description: "Task list for feature 006: Windows Support"
---

# Tasks: Windows Support

**Input**: Design documents from `specs/006-windows-support/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included for CPU logic (constitution VIII); GPU behaviour is checked with the scripted
runs of [quickstart.md](quickstart.md).

**Organization**: By user story. US4 (Linux is not affected) is a rule for every task and has its own
review phase.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)

## Rules for every task

- A Linux source file receives the existing code moved, not rewritten. No `#ifdef` in shared files
  where a file per platform does the job.
- No operating system header in a shared header.
- After every phase: build without warnings, `ctest` passes.

## Phase 1: Setup

- [X] T001 Create `CLAUDE.md` with the language rule
- [X] T002 Amend `.specify/memory/constitution.md` to 2.0.0
- [X] T003 [P] Add `.gitattributes`; extend `.gitignore` with Windows build output

## Phase 2: Foundational (build system)

- [X] T004 Add `cmake/Toolchain.cmake` (MSVC 19.50+ x64 check, `/utf-8`, `NOMINMAX` and related definitions) and include it in `CMakeLists.txt`
- [X] T005 [P] MSVC flag set in `cmake/Warnings.cmake`; third-party suppression in `third_party/CMakeLists.txt` and `src/CMakeLists.txt`
- [X] T006 [P] Prerequisites and hints per platform in `cmake/FindVulkanTools.cmake` and `cmake/QualityGates.cmake`
- [X] T007 [P] Split long literals in `cmake/EmbedTextFile.cmake`
- [X] T008 GLFW window system options only on Linux in `third_party/CMakeLists.txt`
- [X] T009 `cmake/windows/utf8.manifest`, used by the viewer and the unit tests

## Phase 3: User Story 1 - Build, test and view a model on Windows (P1)

**Goal**: both Vulkan backends on the CPU frame path. **Independent test**: quickstart checks 1-4, 9.

- [X] T010 [P] [US1] Tests for `NativeHandle` and a model path with non-ASCII characters in `tests/unit/`
- [X] T011 [US1] `src/core/native_handle.hpp`, `src/core/process.hpp`, `src/core/platform_linux.cpp`, `src/core/platform_windows.cpp`; use them in `src/app/application.cpp`
- [X] T012 [US1] `NativeHandle` in `SharedFrameHandle`, `HandleKind::OpaqueWin32`, `platformHandleKinds()`, `handleKindName()` in `src/render/renderer.hpp`, `src/render/frame_path.*`
- [X] T013 [US1] Fix MSVC errors and warnings in `src/` and `tests/`
- [X] T014 [US1] Python lookup per platform in `tests/CMakeLists.txt`
- [X] T015 [US1] Run quickstart checks 1-4 and 9 for the Vulkan backends

## Phase 4: User Story 2 - Frames stay on the GPU on Windows (P2)

**Goal**: GPU frame path with Win32 handles. **Independent test**: quickstart checks 5-8.

- [X] T016 [US2] `src/render/vulkan_common/external_handles.hpp`, `external_handles_fd.cpp`, `external_handles_win32.cpp`
- [X] T017 [US2] Use them in `interop_extensions.hpp`, `imported_frame.*`, `vulkan_renderer_base.cpp` and `src/viewport/vulkan/shared_frame.*`
- [X] T018 [US2] Iterate over `platformHandleKinds()` in `src/app/frame_path.cpp`
- [X] T019 [US2] Run quickstart checks 5-8 for the Vulkan backends

## Phase 5: User Story 3 - HIPRT backend on Windows (P3)

**Goal**: third backend. **Independent test**: quickstart checks 4-8 with `hiprt`, 10, 11.

- [X] T020 [P] [US3] Tests for the LUID in `tests/unit/device_selection_tests.cpp` and `tests/unit/hiprt_support_tests.cpp`
- [X] T021 [US3] LUID in `src/render/device_info.hpp`, `device_selection.*`, `vulkan_common/vk_device_query.cpp`, `hiprt/support.*`, `hiprt/hip_runtime.cpp`
- [X] T022 [US3] Windows layout in `cmake/FindHipRuntime.cmake`; HIPRT library build with MSVC in `third_party/CMakeLists.txt`
- [X] T023 [US3] `src/render/hiprt/hip_platform.hpp`, `hip_platform_linux.cpp`, `hip_platform_windows.cpp`; use them in `hip_runtime.cpp` and `hiprt_renderer.cpp`
- [X] T024 [US3] Run quickstart checks 4-8 with `hiprt`, 10 and 11

## Phase 6: User Story 4 - Linux is not affected (P1)

- [X] T025 [US4] Review the diff of every shared and Linux file against the previous behaviour
- [X] T026 [US4] Syntax-check the Linux source files on Windows with clang and stub system headers
- [X] T027 [US4] List the open Linux checks in `specs/006-windows-support/validation.md`

## Phase 7: Polish

- [X] T028 [P] Update `README.md` for both platforms
- [X] T029 `format-check` and `tidy` on Windows; adjust `.clang-tidy` header filter
- [X] T030 Write `specs/006-windows-support/validation.md`

## Dependencies

Phase 1 → 2 → 3 → 4 → 5 → 6 → 7. T012 comes before Phase 4 because the shared interface must compile on
Windows in stage 1. T021 does not depend on Phase 4 and could be done earlier.

**Parallel examples**: T005, T006, T007 (separate CMake modules); T010 next to T011; T020 next to T022.

## Implementation Strategy

The minimum useful result is Phase 3: a viewer with both Vulkan backends. Each later phase adds one
capability and is committed separately.
