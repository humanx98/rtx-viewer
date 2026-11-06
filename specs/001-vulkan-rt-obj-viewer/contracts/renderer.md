# Contract: Renderer

Header: `src/render/renderer.hpp` (no GPU API types). Types referenced here are defined in
[data-model.md](../data-model.md).

## Interface

```cpp
namespace rtx::render {

class Renderer {
public:
    virtual ~Renderer() = default;

    // Display name used in the Stats panel, e.g. "Vulkan RT pipeline".
    [[nodiscard]] virtual std::string_view name() const = 0;

    // The device this renderer runs on (as evaluated by device selection).
    [[nodiscard]] virtual const DeviceInfo& device() const = 0;

    // Uploads the mesh and makes the object part of the rendered scene with the given
    // placement. One-time work (uploads, acceleration structure builds) happens here and is
    // never included in RenderResult::gpuTimeMs. Invalidates any previous FrameView.
    [[nodiscard]] virtual std::expected<void, core::Error>
    addObject(scene::ObjectId id, std::shared_ptr<const scene::Mesh> mesh,
              const glm::mat4& placement) = 0;

    // Renders one frame of `extent` pixels from `camera`, waits until the RGBA32F result is in
    // CPU-visible memory, and returns a view of it plus the GPU time of the trace dispatch.
    [[nodiscard]] virtual std::expected<RenderResult, core::Error>
    render(const CameraData& camera, Extent2D extent) = 0;
};

}  // namespace rtx::render
```

## Backend factory (this feature)

```cpp
// src/render/vulkan_rt/vulkan_rt_renderer.hpp — public header, no Vk types
namespace rtx::render::vulkan_rt {

[[nodiscard]] BackendRequirements requirements();

[[nodiscard]] std::expected<std::unique_ptr<Renderer>, core::Error>
createVulkanRtRenderer(const vulkan_common::VulkanInstance& instance, std::uint32_t deviceId);

}
```

`deviceId` is a `DeviceInfo::id` that `evaluateDevices(..., requirements())` marked selectable.
Passing any other id returns `Error{NoCapableDevice}`.

## Behavioural rules (apply to every backend)

1. **Output format**: the renderer renders into a plain GPU buffer of RGBA32F texels (4 floats
   per pixel), not an image. `RenderResult::frame.pixels` holds exactly
   `extent.width * extent.height` `glm::vec4` values, row-major, top row first, byte-identical to
   that GPU buffer — no conversion or quantization.
2. **Pixel meaning**: one primary ray per pixel center. On hit: `rgb = n * 0.5 + 0.5`, where `n`
   is the unit world-space geometric normal of the closest hit triangle, computed from its
   vertex positions in winding order, transformed by the instance placement, **not** flipped
   toward the camera; triangles are hit from both sides. On miss: `rgb = (0.1, 0.1, 0.1)`.
   Alpha is always 1.0.
3. **Timing**: `gpuTimeMs` is measured with GPU timestamps around the ray dispatch only; it
   excludes uploads, acceleration structure builds, image→buffer readback, and anything the
   caller does with the frame. CPU wall-clock time is never used.
4. **Lifetime**: the `FrameView` stays valid until the next call to `render`, `addObject`, or
   destruction. The renderer may reuse its buffers between frames and resizes them when `extent`
   changes.
5. **Empty scene**: `render` succeeds and returns an all-background frame.
6. **Isolation**: the renderer shares no GPU objects with the Viewport; it owns its own logical
   device, queues, memory, and query pool, created from the shared instance.
7. **Re-creation**: destroying a renderer releases all its GPU resources; a new renderer can be
   created on the same or another device and receives all scene objects again via `addObject`.
8. **Errors**: recoverable failures return `Error`; device loss and out-of-memory are logged and
   terminate the process.
9. **Threading**: all calls come from the main thread.

## Vulkan backends: shader resource rule

Applies to `vulkan_rt` now and to the future `vulkan_rq` backend (backend-private, not part of
the C++ interface):

- Every buffer a shader accesses (output, vertices, indices, object table) is reached through a
  buffer device address; the TLAS through its device address
  (`accelerationStructureEXT(address)`).
- All ray tracing stages (raygen, closest hit, miss) share **one** uniform buffer,
  `RtFrameUniforms` (camera inverse matrices, TLAS / output / object-table addresses, extent,
  background color), declared once in `shaders/rt_normals/rt_common.glsl`. It is the only
  descriptor binding (set 0, binding 0). No push constants, no storage-buffer or storage-image
  descriptors.
