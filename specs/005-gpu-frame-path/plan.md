# Implementation Plan: GPU-to-GPU Frame Path

**Branch**: `005-gpu-frame-path` | **Date**: 2026-11-20 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/005-gpu-frame-path/spec.md`

## Summary

Remove the two per-frame copies between the renderer and the viewport when both run on the
same physical GPU. The viewport allocates the RGBA32F frame (one, or two for frames in flight)
as exportable memory with two exportable timeline semaphores and hands plain file descriptors
to the renderer through an API-free interface; the Vulkan renderers import the memory and the
semaphores into their own `VkDevice`, the HIPRT renderer imports them into HIP, and `render()`
writes the frame in place, ordered by the semaphores (or, at the lower level, by the existing
CPU waits). Three layered controls — shared buffer, shared semaphore, frames in flight — are
driven by a pure policy over the user's checkboxes, the startup options and the results of
run-time self-checks that render a 32×32 frame through the shared path and compare it with the
CPU path (with timeouts), so an advertised but broken handover degrades to the next level with
a visible reason. The trace-time scope, the frame format, the single instance and the separate
logical devices are unchanged; Principle III of the constitution is amended to name the two
shared resources. Details: [research.md](research.md), [data-model.md](data-model.md),
[contracts/](contracts/), [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23, GCC 15.2 (unchanged)

**Primary Dependencies**: Vulkan 1.3 with `VK_KHR_external_memory_fd`,
`VK_KHR_external_semaphore_fd`, `VK_EXT_external_memory_dma_buf` (fallback kind), timeline
semaphores (core 1.2); VMA custom pool with `pMemoryAllocateNext`; HIP external memory /
semaphore API through Orochi (`oroImportExternalMemory`, `oroImportExternalSemaphore`,
`oroSignalExternalSemaphoresAsync`, `oroWaitExternalSemaphoresAsync`, present in hipew)

**Storage**: N/A

**Testing**: Catch2 for the pure policy (`decideFramePath`, `requiredLevelMissing`, reason
texts, option parsing); GPU behaviour through the scripted dumps, stats log and switch hooks
in every mode; self-checks exercised by the different-GPU and forced-option runs

**Target Platform**: Linux, dev machine RX 6800M (same GPU for both halves) + Renoir iGPU
(different-GPU case); RADV / Mesa 26, ROCm 7.16

**Project Type**: desktop application (existing CMake project)

**Performance Goals**: GPU path ≥ 3× the CPU-path frame rate on the cube (SC-001); frames in
flight 2 ≥ 1; self-checks ≤ 1 s each

**Constraints**: no GPU API types in shared headers (fds are ints); frame stays RGBA32F;
renderer and viewport keep separate logical devices and the single instance; handover outside
the measured time; CPU path untouched; every change of devices/backend/size drains and
re-decides; runtime failures degrade, never abort

**Scale/Scope**: 3 backends × 1 viewport, 2 handover pairs (vk→vk, hip→vk), 3 levels, ~8 new
files, ~12 edited files, 1 constitution amendment

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | Existing gates; failures as `std::expected` with a new `ErrorCode::Interop`; timeouts bound every wait in the self-checks. |
| II. Backend Isolation | PASS | `Renderer` gains `attachSharedFrame` / `detachSharedFrame` / `render(…, const FrameSync*)` with plain-data arguments (fds, sizes, frame numbers); each backend implements its import privately. The policy is pure and shared. |
| III. Renderer / Viewport Decoupling | **AMEND** | The principle's own deferred-interop clause is now exercised: shared resources are exactly the frame memory and the two handover semaphores, optional, with the CPU path as fallback and outside the measured time. The sentence "MUST NOT share GPU resources" is amended to say so (version 1.3.0); separate logical devices, one instance, RGBA32F and the viewport's own presentation stay. Imported external memory is bound directly rather than through VMA (Complexity Tracking). |
| IV. Measurable Performance | PASS | Timestamps / events still bracket only the dispatch; the readback copy that was outside the scope simply disappears; frames in flight changes which frame's time is reported (previous), not its scope; applied to all backends alike. |
| V. Normalized Scene Model | PASS | Untouched. |
| VI. Device Policy | PASS | Untouched; "same GPU" uses `sameDevice` (PCI identity) of feature 003. |
| VII. Dependency Discipline | PASS | No new dependencies; the Vulkan extensions are optional device extensions probed at run time; HIP functions come from the already-bundled hipew. |
| VIII. CPU-Logic Unit Testing | PASS | Policy and option parsing unit tested without a GPU. |
| Tech stack & layout | PASS | New files in `render/`, `render/vulkan_common/`, `render/hiprt/`, `viewport/vulkan/`, `ui/`, `app/`. |

**Gate result**: PASS with one planned amendment (III), recorded below and executed as the
first task through `/speckit-constitution`.

**Post-design re-check (after Phase 1)**: PASS. Contracts keep every `Vk*` / `hip*` type inside
the Vulkan and HIP directories; the shared headers carry ints and plain structs; the viewport
owns the shared objects so renderer switches never leave dangling imports (detach before
destroy is enforced by the application's drain sequence).

## Project Structure

### Documentation (this feature)

```text
specs/005-gpu-frame-path/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── frame-path-api.md
│   ├── interop.md
│   └── ui-cli.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks output (not created here)
```

### Source Code (repository root)

```text
.specify/memory/constitution.md       # Principle III amendment (1.3.0)
src/
├── core/error.hpp                    # + ErrorCode::Interop
├── render/
│   ├── renderer.hpp                  # + HandleKind, SharedFrameHandle, FrameSync, RenderResult fields,
│   │                                 #   attachSharedFrame / detachSharedFrame / render(…, sync)
│   ├── frame_path.hpp/.cpp           # NEW (pure): InteropLevel, availability, options, user state,
│   │                                 #   FrameConfiguration, decideFramePath, requiredLevelMissing
│   ├── vulkan_common/
│   │   ├── vulkan_device.hpp/.cpp    # optional external-memory/semaphore extensions, timelineSemaphore,
│   │   │                             #   interop support flags
│   │   ├── imported_frame.hpp/.cpp   # NEW: import of memory fds + timeline semaphores per slot
│   │   ├── frame_targets.hpp/.cpp    # output = imported slot when attached
│   │   └── vulkan_renderer_base.*    # attach/detach, render(…, sync): no readback on the GPU path,
│   │                                 #   timeline wait/signal, release barrier, deferred timestamps
│   └── hiprt/hiprt_renderer.cpp      # HIP import of memory + semaphores, render(…, sync)
├── viewport/
│   ├── viewport.hpp                  # + InteropSupport, createSharedFrames, exportSharedFrames,
│   │                                 #   destroySharedFrames, presentSharedFrame, waitForFrameReads,
│   │                                 #   waitRenderDone, readbackSharedFrame
│   └── vulkan/
│       ├── shared_frame.hpp/.cpp     # NEW: export pool, slots, timelines, fds, readback
│       ├── present_device.hpp/.cpp   # extensions + feature, owns SharedFrameSet, timeline submit info
│       ├── frame_presenter.hpp/.cpp  # draw from a shared slot address
│       └── vulkan_viewport.cpp       # interface forwarding
├── ui/main_window.hpp/.cpp           # Frame path section (3 checkboxes + status lines)
└── app/
    ├── frame_path.hpp/.cpp           # NEW: FramePathController (self-checks, decisions, drain,
    │                                 #   attach/detach orchestration, pipelined bookkeeping)
    ├── application.hpp/.cpp          # uses the controller in renderScene / switches / rebuilds / dump
    └── main.cpp                      # --frame-path, --frame-sync, --frames-in-flight
tests/unit/
└── frame_path_tests.cpp              # NEW: policy and option tests
```

**Structure Decision**: the interop lives in three places that already own the resources
(viewport export side, Vulkan import side in `vulkan_common`, HIP import side in the HIPRT
renderer); the decision logic is pure and shared; the orchestration (self-checks, drain,
re-decide) is one application-level controller so `application.cpp` stays readable.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| Principle III wording ("MUST NOT share GPU resources") | The feature is the deferred interop that the same principle reserves; two resources must be shared | Keeping the frame on the CPU path caps the frame rate at the copy speed (the problem being solved); amended with a precise list of what may be shared |
| Imported external memory bound with `vkAllocateMemory`, not VMA ("VMA for all device memory") | VMA cannot import external memory; the import is one dedicated allocation per slot | Re-exporting from VMA on the importer side is impossible; the export side still uses VMA (custom pool) |

**Implementation note (2026-11-20)**: implemented as planned. Deviations recorded in
validation.md: the HIP → Vulkan semaphore level cannot be established on ROCm 7.16 (HIP does not
import syncobj fds on Linux), so HIPRT runs the GPU path with the CPU wait (FR-002 fallback, reason
shown); SC-003's 5 % trace-time band is exceeded for the Vulkan backends because of GPU clock
state, not scope. Required startup options are enforced at startup only; later device or backend
changes fall back like `auto`.
