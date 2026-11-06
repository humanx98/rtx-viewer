# Data Model: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

All types below are plain project types (glm, std). None contains GPU API types. Field names are
indicative; exact spelling is settled in implementation.

## Error (`src/core`)

| Field | Type | Notes |
|-------|------|-------|
| code | `ErrorCode` enum | `FileNotFound`, `FileRead`, `ParseError`, `IndexOutOfRange`, `EmptyMesh`, `DegenerateMesh`, `NoCapableDevice`, `Vulkan`, `Dialog` |
| message | `std::string` | Human-readable; includes the file name for load errors |

Used as `std::expected<T, Error>` by every fallible operation.

## Mesh (`src/scene/mesh.hpp`)

| Field | Type | Rules |
|-------|------|-------|
| positions | `std::vector<glm::vec3>` | Copied verbatim from the OBJ; never modified |
| indices | `std::vector<std::uint32_t>` | Triangle list; `size() % 3 == 0`; every index `< positions.size()` |

Validation (in `ObjMeshLoader`): `indices.size() >= 3` else `EmptyMesh`; AABB extent > 0 on at
least one axis else `DegenerateMesh`. OBJ normals, UVs, groups, materials are not stored.

## Aabb (`src/scene/mesh.hpp`)

| Field | Type | Rules |
|-------|------|-------|
| min | `glm::vec3` | Component-wise minimum over referenced positions |
| max | `glm::vec3` | Component-wise maximum |

Derived: `center = (min + max) / 2`, `largestExtent = max over axes of (max - min)`.

`normalizationMatrix(aabb) = scale(2 / largestExtent) * translate(-center)` — maps the largest
extent exactly onto [-1, 1], preserves proportions (FR-007).

## SceneObject (`src/scene/scene.hpp`)

| Field | Type | Rules |
|-------|------|-------|
| id | `ObjectId` (strong `std::uint32_t`) | Unique within the session, monotonically increasing, never reused |
| name | `std::string` | Source file name (no directory) for display |
| mesh | `std::shared_ptr<const Mesh>` | Immutable after load; shared with renderer upload |
| bounds | `Aabb` | Computed once on the CPU at load |
| placement | `glm::mat4` | Initialized to `normalizationMatrix(bounds)`; editing is out of scope |

## Scene (`src/scene/scene.hpp`)

| Field | Type | Rules |
|-------|------|-------|
| objects | `std::vector<SceneObject>` | Insertion order; starts empty |
| nextId | `ObjectId` | Incremented on every add |

Operations in this feature: `add(name, mesh) -> const SceneObject&` (computes bounds and
placement), `objects()`, `size()`. Remove/edit are future operations (constitution V); the
structure already supports them.

## Camera (`src/scene/camera.hpp`)

**OrbitCamera**

| Field | Type | Rules / default |
|-------|------|-----------------|
| target | `glm::vec3` | Default `(0,0,0)` |
| distance | `float` | `> 0`; default `sqrt(3) / sin(fovY/2)` ≈ 4.53 |
| yaw | `float` (rad) | Default 45°; wraps freely |
| pitch | `float` (rad) | Default 30°; clamped to [-89°, 89°] |
| fovY | `float` (rad) | Fixed 45° |

Derived: `eye = target + distance * dir(yaw, pitch)`, `forward = normalize(target - eye)`,
`right = normalize(cross(forward, worldUp))`, `view = lookAt(eye, target, worldUp)`,
`proj = perspective(fovY, aspect, 0.01, 100)` with Y flipped for Vulkan.

**CameraInput** (filled by UI each frame; zeroed when the Viewport panel is neither hovered nor
focused, and while loading)

| Field | Type |
|-------|------|
| dragDelta | `glm::vec2` (pixels, only while left button held) |
| forward, back, left, right | `bool` (W, S, A, D) |

**CameraController**: `update(OrbitCamera&, const CameraInput&, float dtSeconds)` — rotation
0.005 rad/pixel, translation 1.5 units/s × dt; translation moves `target` (eye follows).
`reset(OrbitCamera&)` restores defaults (called after each successful load).

**CameraData** (`src/render/renderer.hpp`, sent to renderers)

| Field | Type |
|-------|------|
| viewInverse | `glm::mat4` |
| projInverse | `glm::mat4` |

## Frame types (`src/render/renderer.hpp`)

**Extent2D**: `{ std::uint32_t width, height; }` — both > 0 when rendering.

**FrameView** — the RGBA32F frame (constitution III)

| Field | Type | Rules |
|-------|------|-------|
| extent | `Extent2D` | Equals the requested extent |
| pixels | `std::span<const glm::vec4>` | `width * height` texels, row-major, top row first; RGB in [0,1] for hits, `(0.1,0.1,0.1)` background; alpha = 1.0. Valid until the next `render`/`addObject`/destruction |

**RenderResult**: `{ FrameView frame; double gpuTimeMs; }` — `gpuTimeMs` = trace dispatch only.

## GPU-side uniform layouts (backend/viewport-private)

Declared in GLSL and mirrored by a C++ struct inside the owning Vulkan directory only (never in
shared headers). std140 layout; addresses are `uint64_t` (device feature `shaderInt64`).

**RtFrameUniforms** (`render/vulkan_rt`, shared by raygen, closest hit, miss)

| Field | Type | Meaning |
|-------|------|---------|
| viewInverse | mat4 | From `CameraData` |
| projInverse | mat4 | From `CameraData` |
| tlasAddress | uint64 | TLAS device address |
| outputAddress | uint64 | Output buffer: `vec4[width * height]` |
| objectsAddress | uint64 | `ObjectGeometry[]` (`vertexAddress`, `indexAddress` per object) |
| extent | uvec2 | Frame width, height |
| backgroundColor | vec4 | `(0.1, 0.1, 0.1, 1.0)` |

**ViewportUniforms** (`viewport/vulkan`, used by `present_frame` shaders only)

| Field | Type | Meaning |
|-------|------|---------|
| frameAddress | uint64 | Viewport's own frame buffer: `vec4[width * height]` |
| frameExtent | uvec2 | Frame width, height |
| panelOrigin | ivec2 | Top-left of the Viewport panel content in framebuffer pixels |
| srgbCompensate | uint | 1 if the swapchain format is `*_SRGB` |

## Device description (`src/render/device_info.hpp`)

**DeviceInfo**

| Field | Type |
|-------|------|
| id | `std::uint32_t` (index in the API's enumeration order) |
| name | `std::string` |
| vendorId | `std::uint32_t` |
| type | `DeviceType` {`Discrete`, `Integrated`, `Virtual`, `Cpu`, `Other`} |
| apiVersion | `std::uint32_t` (packed major/minor/patch) |
| capabilities | `DeviceCapabilities` bit flags: `AccelerationStructure`, `RayTracingPipeline`, `RayQuery`, `BufferDeviceAddress`, `DeferredHostOperations`, `Synchronization2`, `ShaderInt64`, `Timestamps` |

**BackendRequirements**: `{ std::uint32_t minApiVersion; DeviceCapabilities required; }`

**DeviceCandidate**: `{ DeviceInfo info; bool selectable; std::string reason; }` — reason empty
when selectable; otherwise e.g. "Integrated GPU", "CPU / software device", "Missing
VK_KHR_ray_tracing_pipeline".

## RollingStats (`src/render/render_stats.hpp`)

| Field | Type | Rules |
|-------|------|-------|
| window | duration | 0.5 s |
| refreshInterval | duration | 0.25 s |
| samples | deque of `(time, gpuMs)` | Older than `window` dropped |
| frameTimes | deque of time | For FPS over the same window |
| snapshot | `{ double avgGpuMs; double fps; bool valid; }` | Recomputed at most every `refreshInterval` |

## Application state (`src/app`)

```text
          open dialog confirmed               parse ok → scene.add, renderer.addObject, camera reset
  Idle ──────────────────────────► Loading ──────────────────────────────────────────────► Idle
   ▲  dialog cancelled (no change)    │ parse/upload error → message, scene unchanged
   └──────────────────────────────────┘
  NoDevice (startup: no capable GPU) — window + UI + message; Open stays available but loaded
  objects are kept in the Scene only (nothing is rendered).
```

| State | Rendering | Camera input | File → Open |
|-------|-----------|--------------|-------------|
| Idle | every frame (panel size > 0) | yes (hovered/focused) | enabled |
| Loading | paused, last image + overlay | ignored | disabled |
| NoDevice | none, message in Viewport panel | ignored | enabled |
