# Data Model: Vulkan Ray Query Backend and Runtime Backend Switching

Plain project types only (no GPU API types) unless marked backend-private. Types of feature 001
(`Scene`, `OrbitCamera`, `FrameView`, `RenderResult`, `DeviceInfo`, `RollingStats`) are reused
unchanged.

## BackendId (`src/render/backend_registry.hpp`)

`enum class BackendId : std::uint8_t { VulkanRtPipeline, VulkanRayQuery }` — stable ids; the
enum order is the list order shown in the UI.

## BackendDescriptor

| Field | Type | Rules |
|-------|------|-------|
| id | `BackendId` | unique |
| name | `std::string_view` | display name: `"Vulkan RT pipeline"`, `"Vulkan ray query"` |
| cliId | `std::string_view` | `"vulkan-rt"`, `"vulkan-rq"`; matched case-insensitively by `parseBackendId` |
| requirements | `BackendRequirements` | minimum API version + capability flags (data-model 001) |

`knownBackends()` returns a fixed `std::span<const BackendDescriptor>` of length 2 in id order.

## BackendAvailability

| Field | Type | Rules |
|-------|------|-------|
| backend | `BackendDescriptor` | |
| supported | `bool` | true when `evaluateDevices({device}, backend.requirements)` marks the device selectable |
| reason | `std::string` | empty when supported; otherwise the device-policy reason (e.g. `Missing VK_KHR_ray_query`) |

`evaluateBackends(const DeviceInfo&)` returns one entry per known backend, in list order.

## StartupChoice

| Field | Type |
|-------|------|
| backend | `BackendId` |
| device | `DeviceInfo` |

`chooseStartupBackend(devices, preferred)`: the preferred backend if some device is selectable
for it; else the first backend in list order with a selectable device; else
`Error{NoCapableDevice}` whose message lists, per backend, every device and its reason.

## Switch (application state)

| Field | Type | Rules |
|-------|------|-------|
| target | `BackendId` | the backend selected in the UI |
| previous | `BackendId` | the backend active when the switch started |
| outcome | success / failed(reason) / failed-and-restore-failed | drives Messages and the next state |

Invariants checked after a switch: `scene_.size()` unchanged, `camera_` bit-identical,
`stats_` freshly constructed (no samples), `activeBackend_` = target on success or previous on
failure.

## Application state machine (extended)

```text
                       select other supported backend (UI)            performSwitch() ok
  Idle ───────────────────────────────────────────────────► Switching ───────────────────► Idle
   ▲                                                           │  overlay drawn for one frame,
   │                                                           │  then the rebuild stalls the window
   │  performSwitch() failed, previous backend restored         │
   └───────────────────────────────────────────────────────────┘
                                                               │  restore failed too
                                                               └──────────────────────────► NoDevice
  Loading: unchanged from 001 (selector disabled while Loading; switch cannot start)
```

| State | Rendering | Camera input | File → Open | Backend selector |
|-------|-----------|--------------|-------------|------------------|
| Idle | every frame | yes | enabled | enabled (supported entries) |
| Loading | paused + overlay | ignored | disabled | disabled |
| Switching | paused + "Switching to <name>…" overlay, then stall | ignored | disabled | disabled |
| NoDevice | none, message | ignored | enabled | all entries disabled with reasons |

## UI state additions (`src/ui/main_window.hpp`)

**UiState**: `std::span<const BackendAvailability> backends`, `std::optional<BackendId>
activeBackend`, `std::optional<std::string> switchingToName`.

**UiActions**: `std::optional<BackendId> requestedBackend` — set when the user clicks a
supported, non-active entry while the selector is enabled.

## Startup options (`src/app/main.cpp`)

| Source | Value | Effect |
|--------|-------|--------|
| `--backend <id>` / `--backend=<id>` | `cliId` | preferred startup backend |
| `RTX_VIEWER_BACKEND` | `cliId` | same, lower priority than the option |
| positional args | OBJ paths | loaded at startup (feature 001) |

Unknown id → warning + UI message, default policy applies.

## Backend-private GPU types (unchanged layout, moved)

`RtFrameUniforms` (176 bytes, std140) and `ObjectGeometry` keep the layout of feature 001 and
move to `src/render/vulkan_common/frame_targets.hpp` / `scene_accel.hpp`; the GLSL declaration
moves to `shaders/common/rt_uniforms.glsl`. The ray query compute shader binds the same uniform
buffer at set 0, binding 0 (compute stage) and reads the same object table.

## Comparison report (`tests/compare_frames.py` output)

| Field | Meaning |
|-------|---------|
| size | `WxH` of both images (must match) |
| within_tolerance | fraction of pixels whose R, G and B each differ by ≤ `--tolerance` (8-bit) |
| max_channel_diff | largest per-channel difference over the image |
| outliers | number of pixels above tolerance |
| result | `PASS` / `FAIL` against `--min-fraction` and `--max-diff` |
