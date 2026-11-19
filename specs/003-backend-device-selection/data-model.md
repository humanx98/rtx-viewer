# Data Model: Backend and Device Selection for Renderer and Viewport

Plain project types only (no GPU API types). Types of features 001/002 are reused unchanged
unless listed.

## DeviceIdentity (`src/render/device_info.hpp`)

| Field | Type | Rules |
|-------|------|-------|
| pci | `std::optional<PciAddress>` | `{domain, bus, device, function}` from the API when exposed |
| uuid | `std::array<std::uint8_t, 16>` | driver device UUID; all zero when unknown |

`sameDevice(const DeviceInfo& a, const DeviceInfo& b)`: PCI equal when both present; else UUIDs
equal and non-zero; else names equal. `DeviceInfo` gains `DeviceIdentity identity`.

## BackendRequirements (extended)

| Field | Type | Rules |
|-------|------|-------|
| minApiVersion | `std::uint32_t` | unchanged |
| required | `DeviceCapabilities` | unchanged |
| requireDiscrete | `bool` | default `true`; `false` for presentation (integrated and software devices allowed) |

`evaluateDevices` applies the type rule only when `requireDiscrete` is true. Reason texts
(exact): `Integrated GPU`, `CPU / software device`, `Virtual GPU`, `Unknown device type`,
`Vulkan API version X.Y below required A.B`, `Missing <capability>`, and for presentation
`Cannot present to the window`.

## Renderer device list

`std::vector<DeviceCandidate>` = `evaluateDevices(enumerateRendererDevices(backend),
backendDescriptor(backend).requirements)`, in the backend's enumeration order. Recomputed when
the active backend changes. The active device is the `DeviceInfo::id` the renderer was created
on.

## Viewport device list

`Viewport::presentDevices()` → `std::vector<DeviceCandidate>`: presentation requirements with
`requireDiscrete = false`, plus the surface-support check. `Viewport::presentDeviceId()` is the
active one.

## SwitchRequest (application)

| Field | Type |
|-------|------|
| backend | `BackendId` |
| deviceId | `std::uint32_t` |

`defaultDeviceFor(std::span<const DeviceCandidate>, const DeviceIdentity* current)` →
`std::optional<std::uint32_t>`: the selectable candidate with the same identity, else the first
selectable, else nullopt.

## Startup device choice

`matchDevice(std::span<const DeviceInfo>, std::string_view needle)` →
`std::expected<std::uint32_t, MatchError>` with `enum class MatchError : std::uint8_t { None,
Ambiguous }`; needle compared case-insensitively as a substring of `name`.

| Source | Value | Effect |
|--------|-------|--------|
| `--gpu <text>` / `RTX_VIEWER_GPU` | name substring | renderer device at startup |
| `--viewport-gpu <text>` / `RTX_VIEWER_VIEWPORT_GPU` | name substring | viewport device at startup |

## Application state machine (extended)

```text
  Idle ──(device/backend click)──► Switching ──(performSwitch, stall)──► Idle / NoDevice
  Idle ──(viewport device click)─► RebuildingViewport ──(overlay frame presented)──►
        performViewportRebuild() before the next frame ──► Idle (or exit on double failure)
  Loading: unchanged (both sections disabled)
```

| State | Rendering | Camera | File → Open | Renderer selectors | Viewport selectors |
|-------|-----------|--------|-------------|--------------------|--------------------|
| Idle | yes | yes | enabled | enabled | enabled |
| Loading | paused | ignored | disabled | disabled | disabled |
| Switching | paused + overlay | ignored | disabled | disabled | disabled |
| RebuildingViewport | paused + overlay | ignored | disabled | disabled | disabled |
| NoDevice | none | ignored | enabled | all devices disabled with reasons | enabled |

## UI state additions (`src/ui/main_window.hpp`)

**UiState**: `std::span<const DeviceCandidate> rendererDevices`, `std::optional<std::uint32_t>
activeRendererDevice`, `std::string_view viewportBackendName` ("Vulkan"),
`std::span<const DeviceCandidate> viewportDevices`, `std::optional<std::uint32_t>
activeViewportDevice`, `std::optional<std::string> rebuildingViewportName`.

**UiActions**: `std::optional<std::uint32_t> requestedRendererDevice`,
`std::optional<std::uint32_t> requestedViewportDevice`.

## Viewport-private split (`src/viewport/vulkan`)

- **WindowHost**: GLFW window, surface, ImGui context + GLFW backend, prefer-sRGB flag.
- **PresentDevice**: logical device and queue, allocator, command pool and per-frame sync,
  swapchain, ImGui Vulkan backend, frame presenter; created for one `DeviceInfo::id`.
