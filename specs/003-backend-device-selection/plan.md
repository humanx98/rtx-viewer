# Implementation Plan: Backend and Device Selection for Renderer and Viewport

**Branch**: `003-backend-device-selection` (feature id; work currently on `main`, no git branch
created) | **Date**: 2026-11-19 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/003-backend-device-selection/spec.md`

## Summary

Make the GPU an explicit, visible choice for both halves of the viewer. Every renderer backend
reports its device list through a backend-neutral enumeration in the app factory
(`app/backends.cpp`), the pure device policy (`evaluateDevices`) turns it into a candidate list
with reasons, and the Stats panel shows that list under the backend radio group; choosing a
device goes through the feature-002 switch path, now parameterized by `{backend, device}`. The
Vulkan viewport is split into a persistent window part (GLFW window, surface, ImGui context and
dock layout) and a rebuildable presentation part (logical device, swapchain, sync objects,
ImGui Vulkan backend, frame presenter); a new `Viewport::setDevice()` rebuilds the latter on
another GPU between frames while the window, scene, camera and renderer stay. A `DeviceIdentity`
(PCI address, else driver UUID, else name) added to `DeviceInfo` lets the viewer keep the same
physical GPU when the backend changes (FR-006) and will let HIPRT (feature 004) match HIP
devices to Vulkan ones. `--gpu` / `--viewport-gpu` select devices by a unique name substring
through a pure `matchDevice()`. Details: [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23, GCC 15.2 (unchanged)

**Primary Dependencies**: unchanged; uses `VK_EXT_pci_bus_info` (optional) and the core
Vulkan 1.1 `PhysicalDeviceIDProperties` for device identity

**Storage**: N/A (no persistence of the selection)

**Testing**: Catch2 via `ctest` for `matchDevice`, `DeviceIdentity::same`, the default-device rule,
and the presentation policy (`requireDiscrete = false`); GPU behaviour via scripted dumps and
the switch-test hooks of feature 002

**Target Platform**: Linux, dev machine with three Vulkan devices (Renoir iGPU, RX 6800M, llvmpipe)

**Project Type**: desktop application (existing single CMake project)

**Performance Goals**: viewport rebuild ≤ 2 s on the 1M scene (SC-002); no other targets

**Constraints**: no Vulkan types in shared headers; viewport rebuild happens outside a frame; the
renderer and the viewport remain linked only by the CPU frame path; the stall policy of 002
applies to renderer device switches and viewport rebuilds

**Scale/Scope**: 2 renderer backends, 1 presentation backend, ≤ 3 devices on the dev machine;
~10 touched files, 1 new unit-test file

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | Unchanged toolchain and gates; `std::expected` for switch / rebuild failures. |
| II. Backend Isolation | PASS | Device enumeration per backend lives in `app/backends.cpp` (which already includes both backend public headers); the shared `DeviceInfo` gains plain identity fields only. The `Renderer` interface is unchanged; `Viewport` gains two GPU-free methods (`presentDevices()`, `setDevice()`). |
| III. Renderer / Viewport Decoupling | PASS | The viewport keeps its own `VkDevice`; a rebuild destroys and re-creates only viewport-owned objects. The renderer's `FrameView` is re-uploaded after a rebuild through the same CPU path. Renderer and viewport may target different physical devices, as III allows. Single `VkInstance` unchanged. |
| IV. Measurable Performance | PASS | Timing code untouched; stats reset on every renderer switch (device or backend) as in 002. |
| V. Normalized Scene Model | PASS | Scene untouched; objects re-added on renderer switches. |
| VI. Device Policy | PASS | This feature implements VI: one device list per active backend with integrated / incapable devices disabled and the reason shown; filtering stays pure CPU (`evaluateDevices`, extended with a `requireDiscrete` flag for presentation) and unit tested. |
| VII. Dependency Discipline | PASS | No new dependencies; `VK_EXT_pci_bus_info` is an optional instance-level query. |
| VIII. CPU-Logic Unit Testing | PASS | New tests for identity, name matching, default-device rule, presentation policy. |
| Tech stack & layout | PASS | Changes in `src/render` (device_info, device_selection, backend_registry), `src/viewport/vulkan`, `src/ui`, `src/app`. |

**Gate result**: PASS (no deviations).

**Post-design re-check (after Phase 1)**: PASS. The contracts keep `vk::` types inside the
Vulkan directories; `DeviceIdentity` is plain data; the viewport split (`WindowHost` +
`PresentDevice`) is internal to `viewport/vulkan`.

## Project Structure

### Documentation (this feature)

```text
specs/003-backend-device-selection/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── device-lists.md
│   ├── viewport.md
│   ├── ui.md
│   └── cli.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks output (not created here)
```

### Source Code (repository root)

```text
src/
├── render/
│   ├── device_info.hpp               # + DeviceIdentity {pci, uuid}, sameDevice()
│   ├── device_selection.hpp/.cpp     # + BackendRequirements::requireDiscrete (default true),
│   │                                 #   matchDevice(), defaultDeviceFor(), reason texts
│   ├── backend_registry.hpp/.cpp     # unchanged API; requirements keep requireDiscrete = true
│   └── vulkan_common/
│       └── vk_device_query.cpp       # fills DeviceIdentity (VK_EXT_pci_bus_info, deviceUUID)
├── viewport/
│   ├── viewport.hpp                  # + presentDevices(), setDevice(), presentDeviceId()
│   └── vulkan/
│       ├── vulkan_viewport.hpp       # + presentationRequirements()
│       ├── vulkan_viewport.cpp       # split: WindowHost (persistent) + PresentDevice (rebuildable)
│       ├── present_device.hpp/.cpp   # NEW: device, queue, allocator, swapchain, sync, ImGui
│       │                             #      Vulkan backend, FramePresenter; create/destroy
│       ├── swapchain.*               # unchanged
│       └── frame_presenter.*         # unchanged
├── ui/
│   ├── main_window.hpp/.cpp          # Renderer section (backend + device radios),
│   │                                 # Viewport section (backend + device radios), overlays
│   └── messages.*                    # unchanged
└── app/
    ├── main.cpp                      # --gpu / --viewport-gpu, env vars
    ├── backends.hpp/.cpp             # + enumerateRendererDevices(BackendId, instance)
    └── application.hpp/.cpp          # SwitchRequest{backend, device}, State::RebuildingViewport,
                                      # viewport rebuild outside the frame, startup device choice
tests/unit/
└── device_selection_tests.cpp        # + identity, matchDevice, defaultDeviceFor, presentation policy
```

**Structure Decision**: no new libraries. `rtx_viewport_vulkan` gains `present_device.cpp`;
everything else is edits to existing files. The HIPRT feature (004) will add its own
`enumerateRendererDevices` case in `app/backends.cpp` and fill `DeviceIdentity::pci` from HIP.

## Complexity Tracking

No constitution violations; nothing to justify.

**Implementation note (2026-11-19)**: implemented as planned, no deviations. One detail not in
research R4: `ImGui_ImplVulkan_Shutdown()` destroys the platform windows and clears the main
viewport's platform handle, which the still-alive GLFW backend reads every frame; the viewport
restores the handle after each rebuild (`vulkan_viewport.cpp`, `setDevice`).
