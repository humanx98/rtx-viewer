# Research: Backend and Device Selection for Renderer and Viewport

No `NEEDS CLARIFICATION` remains. Each entry gives the decision, the reasoning and alternatives.

## R1. Device identity across backends and APIs

- **Decision**: `DeviceInfo` gains `DeviceIdentity { std::optional<PciAddress> pci;
  std::array<std::uint8_t, 16> uuid; }` with `PciAddress { domain, bus, device, function }`.
  `sameDevice(a, b)`: equal PCI addresses when both are present; else equal non-zero UUIDs; else
  equal names. Vulkan fills `pci` from `VK_EXT_pci_bus_info` (`PhysicalDevicePCIBusInfoPropertiesEXT`,
  present on RADV: the dev machine reports `pciBus = 7` for the RX 6800M and `3` for Renoir) and
  `uuid` from `PhysicalDeviceIDProperties::deviceUUID` (core 1.1). HIP (feature 004) will fill
  `pci` from `hipDeviceProp_t::pciDomainID/pciBusID/pciDeviceID`.
- **Rationale**: FR-006 (keep the physical GPU across backend switches) and the HIPRT match of
  feature 004 need an identity that is stable across APIs; PCI address is the only one both
  expose. llvmpipe has no PCI address and a zero-ish UUID, so the name fallback covers it.
- **Alternatives**: name only (ambiguous with two identical cards); UUID only (not exposed by HIP).

## R2. Device lists per renderer backend

- **Decision**: `app/backends.cpp` gains
  `std::vector<DeviceInfo> enumerateRendererDevices(BackendId, const VulkanInstance&)`; both
  Vulkan backends return `instance.devices()`. The UI list is
  `evaluateDevices(devices, backendDescriptor(id).requirements)` (candidates with reasons),
  computed by the app whenever the active backend changes. `BackendAvailability` of 002 stays
  as the backend-level summary ("supported if any device is selectable").
- **Rationale**: keeps the registry pure (no Vulkan) while letting each backend own its list
  (constitution VI: "every physical GPU reported by the active backend's API"); HIPRT adds a
  case returning HIP devices.
- **Alternatives**: enumeration inside `Renderer` (needs a renderer before choosing its device);
  a virtual `BackendModule` interface (more structure than two cases warrant).

## R3. Presentation device list and policy

- **Decision**: `BackendRequirements` gains `bool requireDiscrete{true}`; `evaluateDevices`
  skips the type check when it is false. The Vulkan viewport publishes
  `presentationRequirements()` = API 1.3 + `BufferDeviceAddress | ShaderInt64 |
  DynamicRendering | Synchronization2`, `requireDiscrete = false`. `Viewport::presentDevices()`
  returns `DeviceCandidate`s: `evaluateDevices(instance.devices(), presentationRequirements())`
  merged with a surface check per device — no graphics queue family with
  `getSurfaceSupportKHR == true` or missing `VK_KHR_swapchain` adds the reason "Cannot present to
  the window". The llvmpipe software device is a valid presentation device if it passes those
  checks (slow but allowed; it is not a discrete-only policy).
- **Rationale**: the discrete-only rule exists for the benchmark, not for presentation (spec
  Assumptions); reusing `evaluateDevices` keeps one wording for reasons.
- **Alternatives**: a separate presentation evaluator (duplicated logic).

## R4. Viewport split and rebuild

- **Decision**: `VulkanViewport` is split into:
  - `WindowHost` (persistent): GLFW window, `vk::SurfaceKHR`, ImGui context +
    `imgui_impl_glfw`, `preferSrgb`, size cache, `MainWindow` dock layout untouched (it lives in
    the ImGui context, which survives).
  - `PresentDevice` (rebuildable, new `present_device.hpp/.cpp`): `vk::Device`, queue, VMA,
    command pool/buffers, fences/semaphores, `Swapchain`, `imgui_impl_vulkan` init/shutdown,
    `FramePresenter`. `create(instance, deviceId, surface, framebufferSize)` /
    `destroy()` with the usual reverse order after `waitIdle`.
  `Viewport::setDevice(deviceId)`: must be called outside a frame; destroys the current
  `PresentDevice`, creates a new one; on failure re-creates the previous one and returns the
  first error; if that fails too, returns an error flagged fatal and the app exits.
  `ImGui_ImplVulkan_Shutdown()` + `ImGui_ImplVulkan_Init()` re-create the font texture on the new
  device; the ImGui context, dock layout and `ImGui_ImplGlfw` state persist.
- **Rationale**: FR-009 (window, size, layout kept); the ImGui docking backend keeps its state in
  the context, so only the renderer backend of ImGui needs re-init.
- **Alternatives**: recreate the whole window (loses layout and position, flickers).

## R5. When the rebuild runs

- **Decision**: the app loop becomes `if (pendingViewportRebuild_) performViewportRebuild();
  if (!beginFrame()) continue; frame(); endFrame();`. Clicking a viewport device sets
  `State::RebuildingViewport` + `pendingViewportRebuild_`; the current frame draws the overlay
  "Rebuilding viewport on <GPU>…" and is presented; the rebuild then happens before the next
  `beginFrame` (no frame in flight, nothing recorded). After it, `state_` returns to `Idle` and
  the next `frame()` renders and uploads a frame, so the image is visible on the first frame
  after the rebuild (FR-009).
- **Rationale**: a rebuild inside `frame()` would run between `beginFrame` and `endFrame` with a
  command buffer open on the old device.
- **Alternatives**: rebuild in `endFrame` (hidden control flow).

## R6. Renderer switch generalized to {backend, device}

- **Decision**: `pendingSwitch_` becomes `SwitchRequest { BackendId backend; std::uint32_t
  deviceId; }`; `performSwitch()` is unchanged otherwise (stats reset, destroy, create on the
  requested device, re-add objects, restore the previous `{backend, device}` on failure).
  Backend click → device = `defaultDeviceFor(candidatesOfNewBackend, currentDeviceIdentity)`
  (FR-006, pure: same identity if selectable, else first selectable, else none → the click is
  ignored and the backend is disabled anyway). Device click → `{activeBackend_, device}`. Device
  switches use the overlay text "Switching to <backend> on <GPU>…".
- **Rationale**: one path for both kinds of switch; the scripted `RTX_VIEWER_SWITCH_TEST` keeps
  working (alternates backends with the default-device rule).
- **Alternatives**: separate device-switch path (duplicate).

## R7. Startup options and name matching

- **Decision**: `matchDevice(std::span<const DeviceInfo>, std::string_view needle)` →
  `std::expected<std::uint32_t, MatchError{None, Ambiguous}>` with case-insensitive substring
  search over `DeviceInfo::name`. `--gpu` is resolved against the startup backend's candidates:
  no match → message `No device matches '<text>'`; several → `'<text>' matches several devices:
  a, b`; a non-selectable match → `<name> cannot be used for rendering: <reason>`; in all cases
  the default rule of 002 applies. `--viewport-gpu` likewise against `presentDevices()` with
  "cannot present". Environment variables `RTX_VIEWER_GPU` / `RTX_VIEWER_VIEWPORT_GPU` have lower
  priority than the options. The viewport default stays "renderer's device if presentable,
  else first presentable".
- **Rationale**: spec clarification (substring only); exact-one-match avoids silent surprises.
- **Alternatives**: indices (rejected by the owner).

## R8. UI layout

- **Decision**: Stats panel, top to bottom: `SeparatorText("Renderer")` → backend radio group
  (002) → `TextDisabled("Device")` + one radio per `DeviceCandidate` (`name`, disabled with
  `(reason)` when not selectable) → `SeparatorText("Viewport")` → backend radio group with the
  single entry "Vulkan" (selected, disabled) → device radios for `presentDevices()` → GPU lines
  are replaced by the selected radios (the device in use is the selected one; the text
  `Renderer: <backend> on <GPU>` / `Viewport: Vulkan on <GPU>` is shown as one summary line
  each) → trace time / FPS / Objects / Messages. Both sections are disabled while Loading,
  Switching or RebuildingViewport.
- **Rationale**: FR-002/003/008 with the controls of 002; radio groups show disabled reasons
  inline.
- **Alternatives**: combo boxes (hide reasons).

## R9. Validation on the dev machine

- **Decision**: the renderer device switch cannot be exercised (one selectable device) — the
  rule and the matching are unit tested, and the UI shows the disabled entries (SC-001). The
  viewport switch is exercised with the Renoir iGPU (`--viewport-gpu "Radeon Graphics"` and the
  UI). SC-004 uses frame dumps with the viewport on each GPU. A new scripted hook
  `RTX_VIEWER_VIEWPORT_SWITCH_TEST=<n>` alternates the viewport between the first two presentable
  devices n times (like `RTX_VIEWER_SWITCH_TEST`) for SC-003.
- **Rationale**: keeps the automated coverage of 002.
