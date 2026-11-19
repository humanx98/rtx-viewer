---

description: "Task list for feature 003: Backend and Device Selection for Renderer and Viewport"
---

# Tasks: Backend and Device Selection for Renderer and Viewport

**Input**: Design documents from `specs/003-backend-device-selection/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included. Constitution VIII requires Catch2 tests for CPU logic (device identity, name
matching, default-device rule, presentation policy); GPU behaviour is validated with the scripted
hooks and dumps per [quickstart.md](quickstart.md). Write each test task before the
implementation it covers and confirm it fails first.

**Organization**: Tasks are grouped by user story so each story can be implemented and checked on
its own.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: User story the task belongs to (US1, US2, US3)
- Every task names the exact file(s) it touches

## Path Conventions

Single CMake project at the repository root: `src/<module>/`, `tests/unit/` (see the Project
Structure in [plan.md](plan.md)).

## Project-wide rules for every task

- Rules of features 001/002 still apply (C++23 `-Werror`, `std::expected`, plain `vk::`
  handles, no Vulkan / GLFW / ImGui types outside the Vulkan directories and `src/ui/`, buffer
  frame path, timestamps around the dispatch only).
- A viewport rebuild runs only between frames (after `endFrame`, before `beginFrame`).
- After every phase: `cmake --build --preset debug`, `ctest --preset debug`, `format-check` and
  `tidy` stay clean; `tests/isolation_check.cmake` is part of `ctest`.

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Build-system entries for the new source file

- [ ] T001 Add `viewport/vulkan/present_device.cpp` to `rtx_viewport_vulkan` in `src/CMakeLists.txt` (no other build changes are needed; `device_selection_tests.cpp` is already part of `rtx_unit_tests`).

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Device identity, the extended device policy and name matching — pure CPU, used by
every story.

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [ ] T002 [P] Extend `tests/unit/device_selection_tests.cpp` per [contracts/device-lists.md](contracts/device-lists.md): `sameDevice` (equal PCI → true even with different names; one side without PCI → UUIDs compared; both unknown → names compared); `evaluateDevices` with `requireDiscrete = false` (integrated and CPU devices selectable when capabilities match) and with `true` (unchanged reasons); `matchDevice` (`"6800"` → the RX 6800M id, `"radeon"` on the dev list → `MatchError::Ambiguous`, `"nvidia"` → `MatchError::None`, case-insensitive); `defaultDeviceFor` (same identity selectable → that id; same identity not selectable → first selectable; no selectable → nullopt; `current == nullptr` → first selectable).
- [ ] T003 [P] Extend `src/render/device_info.hpp`: `struct PciAddress { std::uint32_t domain, bus, device, function; }` with defaulted `<=>`, `struct DeviceIdentity { std::optional<PciAddress> pci; std::array<std::uint8_t, 16> uuid{}; }` ("all zero = unknown"), `DeviceInfo::identity`, and `BackendRequirements::requireDiscrete{true}` ("false for presentation").
- [ ] T004 Implement in `src/render/device_selection.hpp` and `src/render/device_selection.cpp` (depends on T002, T003): `bool sameDevice(const DeviceInfo&, const DeviceInfo&)` (PCI when both present, else non-zero UUIDs, else names); `evaluateDevices` honouring `requireDiscrete` (skip the type reason when false); `enum class MatchError : std::uint8_t { None, Ambiguous }` and `std::expected<std::uint32_t, MatchError> matchDevice(std::span<const DeviceInfo>, std::string_view needle)` (case-insensitive substring of `name`, exactly one match); `std::optional<std::uint32_t> defaultDeviceFor(std::span<const DeviceCandidate>, const DeviceIdentity* current)`. Pass T002.
- [ ] T005 Fill `DeviceIdentity` in `src/render/vulkan_common/vk_device_query.cpp`: query `vk::PhysicalDeviceProperties2` chained with `vk::PhysicalDeviceIDProperties` (core 1.1, `deviceUUID`) and, when the device lists `VK_EXT_pci_bus_info`, `vk::PhysicalDevicePCIBusInfoPropertiesEXT` (`pciDomain/pciBus/pciDevice/pciFunction` → `identity.pci`); log `Device N: name (pci dddd:bb:dd.f)` at startup in `src/app/application.cpp`.
- [ ] T006 [P] Add `enumerateRendererDevices(render::BackendId, const VulkanInstance&)` to `src/app/backends.hpp` and `src/app/backends.cpp`: both Vulkan backends return `instance.devices()` (enumeration order unchanged); document that feature 004 adds the HIPRT case.

**Checkpoint**: `ctest` passes with the new device-selection tests; startup log shows PCI
addresses for the Renoir and RX 6800M devices.

---

## Phase 3: User Story 1 - Choose the GPU the renderer runs on (Priority: P1) 🎯 MVP

**Goal**: A device list under the renderer backend selector; choosing a device re-creates the
renderer there through the feature-002 switch path, now `{backend, device}`.

**Independent Test**: Stats shows the three dev-machine devices under the backend group with
Renoir `(Integrated GPU)` and llvmpipe `(CPU / software device)` disabled and the RX 6800M
selected; the default-device rule and the switch path are unit tested and exercised by
`RTX_VIEWER_SWITCH_TEST` (quickstart scenarios 1, 5, 6).

### Implementation for User Story 1

- [ ] T007 [P] [US1] Extend `src/ui/main_window.hpp`: `UiState` gains `std::span<const render::DeviceCandidate> rendererDevices` and `std::optional<std::uint32_t> activeRendererDevice`; `UiActions` gains `std::optional<std::uint32_t> requestedRendererDevice`. No ImGui types in the header.
- [ ] T008 [US1] Extend `src/ui/main_window.cpp` (depends on T007) per [contracts/ui.md](contracts/ui.md): rename the backend section to `SeparatorText("Renderer")`; after the backend radios add `TextDisabled("Device")` and one `RadioButton(name, active)` per `rendererDevices` entry, disabled (`BeginDisabled`) with `SameLine(); TextDisabled("(%s)", reason)` and a tooltip when not selectable; clicking a selectable non-active entry sets `requestedRendererDevice`; replace the `GPU:` line with the summary `Renderer: <backend> on <device>` (or `Renderer: none`); the whole section disabled while loading, switching or rebuilding (reuse the group-enabled flag).
- [ ] T009 [US1] Generalize the switch in `src/app/application.hpp` and `src/app/application.cpp` (depends on T004, T006, T008): replace `pendingSwitch_` by `std::optional<SwitchRequest> pendingSwitch_` with `struct SwitchRequest { render::BackendId backend; std::uint32_t deviceId; }`; keep `rendererDevices_` (`std::vector<render::DeviceCandidate>`, recomputed from `evaluateDevices(enumerateRendererDevices(backend, *instance_), backendDescriptor(backend).requirements)` whenever the active backend changes) and `deviceId_` as the active device; backend click → device = `defaultDeviceFor(candidates of the new backend, &currentDevice.identity)` (ignore the click when nullopt); device click → `{activeBackend_, device}`; `performSwitch()` creates the renderer on `request.deviceId`, sets `deviceId_` on success, restores the previous `{backend, device}` on failure with the messages `Failed to switch to <backend> on <device>: <reason>` / `Failed to restore <backend> on <device>: <reason>`; `uiState()` fills `rendererDevices`, `activeRendererDevice`, and the overlay text `Switching to <backend> on <device>…` for device switches (backend switches keep the 002 text); `RTX_VIEWER_SWITCH_TEST` keeps alternating backends with the default-device rule; the startup choice of 002 stores `deviceId_` and computes `rendererDevices_`.
- [ ] T010 [US1] Run quickstart scenarios 1 and 6 and `RTX_VIEWER_SWITCH_TEST=10` on the 1M model with the validation layer on; record the results in `specs/003-backend-device-selection/validation.md` (create it with the automated-gates and scenario tables of feature 002's record).

**Checkpoint**: the renderer section shows every device with reasons; backend switches keep the
physical GPU; no validation messages.

---

## Phase 4: User Story 2 - Choose the GPU the viewport presents on (Priority: P2)

**Goal**: A Viewport section with the presentation backend and device lists; choosing a device
rebuilds presentation on it between frames while the window, scene, camera and renderer stay.

**Independent Test**: select the Renoir iGPU under Viewport: overlay, brief stall, image back,
summary `Viewport: Vulkan on AMD Radeon Graphics …`, renderer still on the RX 6800M; dumps with
the viewport on each GPU are identical (quickstart scripted check and scenarios 2, 3, 4, 7).

### Implementation for User Story 2

- [ ] T011 [P] [US2] Extend `src/viewport/viewport.hpp` per [contracts/viewport.md](contracts/viewport.md): `struct SetDeviceError { core::Error error; bool fatal; }`, pure virtual `presentDevices()`, `presentDeviceId()`, `setDevice(std::uint32_t)`; and `render::BackendRequirements presentationRequirements()` in `src/viewport/vulkan/vulkan_viewport.hpp` (API 1.3, `BufferDeviceAddress | ShaderInt64 | DynamicRendering | Synchronization2`, `requireDiscrete = false`).
- [ ] T012 [US2] Create `src/viewport/vulkan/present_device.hpp` and `src/viewport/vulkan/present_device.cpp` (depends on T011): move-only `PresentDevice` owning the logical device + queue family/queue, VMA allocator, command pool and per-frame command buffers, fences and semaphores, `Swapchain`, the ImGui Vulkan backend (`ImGui_ImplVulkan_LoadFunctions` + `Init` for the swapchain format, `Shutdown` on destroy) and `FramePresenter`; `create(const VulkanInstance&, std::uint32_t deviceId, vk::SurfaceKHR, vk::Extent2D framebufferSize, bool preferSrgb)` (fails with a reason when the device has no graphics queue that can present to the surface or lacks `VK_KHR_swapchain`), `destroy()` (wait idle, reverse order), and the per-frame operations currently in `VulkanViewport` (`acquire`, `beginCommandBuffer`, `recordAndPresent`, `uploadFrame`, `drawFrame`, `recreateSwapchain`). Extracted from `vulkan_viewport.cpp` without behaviour changes.
- [ ] T013 [US2] Rewrite `src/viewport/vulkan/vulkan_viewport.cpp` (depends on T012): `VulkanViewport` keeps the window host (GLFW window, surface, ImGui context + GLFW backend, prefer-sRGB flag, framebuffer size) and a `PresentDevice` member; `presentDevices()` = `evaluateDevices(instance.devices(), presentationRequirements())` with the surface-support / swapchain-extension check adding the reason `Cannot present to the window`; `presentDeviceId()`; `setDevice(id)`: no-op when `id == presentDeviceId()`, otherwise (outside a frame) destroy the current `PresentDevice`, create a new one on `id`, on failure re-create the previous one and return `{error, fatal=false}`, if that fails too return `{error, fatal=true}`; the initial device choice (preferred renderer device if presentable, else first presentable) uses the same list; `beginFrame` / `endFrame` / `uploadFrame` / `drawFrame` delegate to the `PresentDevice`.
- [ ] T014 [P] [US2] Extend `src/ui/main_window.hpp` and `src/ui/main_window.cpp`: `UiState` gains `std::string_view viewportBackendName`, `std::span<const render::DeviceCandidate> viewportDevices`, `std::optional<std::uint32_t> activeViewportDevice`, `std::optional<std::string> rebuildingViewportName`; `UiActions` gains `requestedViewportDevice`; `SeparatorText("Viewport")` section after the renderer section: a backend radio group with the single disabled, selected entry `Vulkan`, `Device` label + device radios (disabled with `(reason)` when not presentable), summary `Viewport: Vulkan on <device>`; the overlay `Rebuilding viewport on <device>…` when `rebuildingViewportName` is set (camera input ignored, Open disabled, both sections disabled).
- [ ] T015 [US2] Extend `src/app/application.hpp` and `src/app/application.cpp` (depends on T009, T013, T014): `State::RebuildingViewport`, `std::optional<std::uint32_t> pendingViewportRebuild_`; a viewport device click in Idle or NoDevice sets the state and the pending id (ignored when equal to `viewport_->presentDeviceId()`); the main loop in `run()` becomes `if (pendingViewportRebuild_) performViewportRebuild(); if (!viewport_->beginFrame()) continue; …`; `performViewportRebuild()` calls `setDevice`, logs `Viewport moved to <device> in <s> s, RSS <MB> MB`, on non-fatal failure adds `Failed to move the viewport to <device>: <reason>`, on fatal failure logs and exits the loop with code 1; `uiState()` fills `viewportBackendName = "Vulkan"`, `viewportDevices = viewport_->presentDevices()` (cached, refreshed after each rebuild), `activeViewportDevice`, `rebuildingViewportName`; after a rebuild the next `frame()` renders and uploads normally so the image is back within one frame.
- [ ] T016 [US2] Add the `RTX_VIEWER_VIEWPORT_SWITCH_TEST=<n>` hook to `src/app/application.hpp` and `src/app/application.cpp` per [contracts/cli.md](contracts/cli.md): after the command-line models are loaded and the renderer switch test (if any) is done, alternate the viewport between the first two presentable devices n times, one rebuild per frame cycle; the frame dump waits until it finishes.
- [ ] T017 [US2] Run the scripted checks of [quickstart.md](quickstart.md) (viewport on Renoir vs default: identical dumps; `RTX_VIEWER_VIEWPORT_SWITCH_TEST=10` on the 1M model: durations ≤ 2 s, stable RSS, no validation messages) and record them in `specs/003-backend-device-selection/validation.md`; fix any validation message about objects destroyed in use (ImGui Vulkan backend shutdown order, in-flight fences) in `src/viewport/vulkan/present_device.cpp`.

**Checkpoint**: viewport device switching works both ways on the dev machine; frames do not
depend on the presentation device.

---

## Phase 5: User Story 3 - Pick devices for scripted runs (Priority: P3)

**Goal**: `--gpu` / `--viewport-gpu` (and environment variables) select devices by name substring
with clear messages on bad values.

**Independent Test**: `--gpu 6800` renders on the RX 6800M; `--gpu Renoir`, `--gpu Radeon`,
`--gpu nvidia` each produce one explanatory message and the default; `--viewport-gpu "Radeon
Graphics"` presents on Renoir (quickstart "Startup option errors" and scenario 8).

### Implementation for User Story 3

- [ ] T018 [US3] Extend `src/app/main.cpp`: parse `--gpu <text>` / `--gpu=<text>` and `--viewport-gpu <text>` / `--viewport-gpu=<text>` (environment `RTX_VIEWER_GPU` / `RTX_VIEWER_VIEWPORT_GPU` as lower-priority defaults), update `--help`, and pass a `StartupOptions { std::optional<std::string> backend, gpu, viewportGpu; }` to `Application::run`.
- [ ] T019 [US3] Resolve the options in `src/app/application.cpp` (depends on T009, T015, T018): after the startup backend is chosen, `matchDevice(rendererDevices, gpu)`; `MatchError::None` → message `No device matches '<text>'`, `Ambiguous` → `'<text>' matches several devices: <a>, <b>`, a non-selectable match → `<device> cannot be used for rendering: <reason>`; otherwise create the renderer on the matched device (replacing the 002 default); for `viewportGpu` match against `viewport_->presentDevices()` and call `setDevice` before the first frame (messages `… cannot present to the window: <reason>` etc.); log `Renderer device: <name> (option|default)` and `Viewport device: <name> (option|default)`.
- [ ] T020 [US3] Run the "Startup option errors" checks and scenario 8 of [quickstart.md](quickstart.md); record them in `specs/003-backend-device-selection/validation.md`.

**Checkpoint**: all three stories validated on the dev machine.

---

## Phase 6: Polish & Cross-Cutting Concerns

- [ ] T021 [P] Update `README.md`: the `--gpu` / `--viewport-gpu` options and environment variables, the Renderer / Viewport sections of the Stats panel, and the new hook `RTX_VIEWER_VIEWPORT_SWITCH_TEST`.
- [ ] T022 [P] Add `src/viewport/vulkan/present_device.hpp` is internal (no change to `tests/isolation_check.cmake` needed); verify the check still passes and that `src/viewport/viewport.hpp` gained no Vulkan types by running `cmake -DSOURCE_DIR=$PWD -P tests/isolation_check.cmake`.
- [ ] T023 Run `cmake --build --preset debug --target format tidy`, fix every finding in `src/` and `tests/`; build the `release` preset warning-free.
- [ ] T024 Run the full `ctest --preset debug` and the scripted checks once more after the gates; finalize `specs/003-backend-device-selection/validation.md` (automated-gates table, clang-tidy section).
- [ ] T025 Mark every task done in `specs/003-backend-device-selection/tasks.md` and add the implementation note to `specs/003-backend-device-selection/plan.md` Complexity Tracking (no deviations).

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: T001 only; the new file may be added to CMake before it exists only if a placeholder is created, so do T001 together with T012.
- **Foundational (Phase 2)**: T002, T003, T006 in parallel; T004 after T002/T003; T005 after T003. Blocks every story.
- **US1 (Phase 3)**: T007 → T008 → T009 → T010.
- **US2 (Phase 4)**: T011 → T012 → T013; T014 in parallel with T012/T013; T015 after T009, T013, T014; T016 after T015; T017 last.
- **US3 (Phase 5)**: T018 in parallel with US2; T019 after T009, T015, T018; T020 last.
- **Polish (Phase 6)**: after the desired stories.

### Within Each User Story

- Tests first (T002 before T004); interfaces (`viewport.hpp`, `main_window.hpp`) before implementations; app wiring last; scripted validation closes the story.
- Tasks editing the same file are sequential: `src/app/application.cpp` (T005, T009, T015, T016, T019), `src/ui/main_window.cpp` (T008, T014), `src/ui/main_window.hpp` (T007, T014), `src/viewport/vulkan/vulkan_viewport.cpp` (T013 only).

### Parallel Opportunities

- Foundational: T002, T003, T006 together.
- US1: T007 while T004/T005 finish.
- US2: T011 + T014 together; T012 → T013 as one stream.
- US3: T018 any time after Phase 2.
- Polish: T021, T022 together.

---

## Parallel Example: User Story 2

```bash
# Launch together after Phase 3:
Task: "Extend src/viewport/viewport.hpp with presentDevices/presentDeviceId/setDevice"
Task: "Extend src/ui/main_window.hpp/.cpp with the Viewport section"
# Then, sequentially:
Task: "Create src/viewport/vulkan/present_device.hpp/.cpp"
Task: "Rewrite src/viewport/vulkan/vulkan_viewport.cpp around PresentDevice"
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Phase 1 + Phase 2 (identity, policy, matching, enumeration).
2. Phase 3: renderer device list + generalized switch.
3. **Stop and validate**: Stats shows all devices with reasons; `RTX_VIEWER_SWITCH_TEST` passes.

### Incremental Delivery

1. US1 → device list and `{backend, device}` switch.
2. US2 → viewport split and rebuild on another GPU (the risky part; identical-frame check).
3. US3 → startup options.
4. Polish → docs, gates, validation record.

---

## Notes

- 25 tasks: Setup 1, Foundational 5, US1 4, US2 7, US3 3, Polish 5.
- [P] = different files and no dependency on an unfinished task.
- Commit after each phase; the Phase 4 identical-frame check (SC-004) is the safety net for the viewport split.
