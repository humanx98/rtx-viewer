# Contract: VulkanRendererBase and the Ray Query Backend

Internal to the Vulkan implementation directories (`render/vulkan_common`, `render/vulkan_rt`,
`render/vulkan_rq`); never included from shared headers.

## `vulkan_common::VulkanDevice` (`vulkan_device.hpp`)

Move-only owner of one logical device for one renderer:

```cpp
struct DeviceSpec {
    std::vector<const char*> extensions;         // e.g. VK_KHR_ray_query
    std::function<void(vk::PhysicalDeviceFeatures2&, vk::PhysicalDeviceVulkan12Features&,
                       vk::PhysicalDeviceVulkan13Features&, void*& chainTail)> enableFeatures;
};
[[nodiscard]] std::expected<void, core::Error>
create(const VulkanInstance& instance, std::uint32_t deviceId, const DeviceSpec& spec);
// accessors: physicalDevice(), device(), dispatch(), queueFamily(), queue(), allocator(),
// commandPool(), timestampPeriodNs(), timestampMask(), accelerationStructureProperties(),
// rayTracingPipelineProperties() (zero-initialized when the extension is absent)
```

Queue family: first with graphics + compute and `timestampValidBits > 0`. Destruction order:
command pool → allocator → device.

## `vulkan_common::VulkanRendererBase` (`vulkan_renderer_base.hpp`)

```cpp
class VulkanRendererBase : public Renderer {
public:
    // Renderer: device() and addObject() are final; render() is final and calls the hooks.
    [[nodiscard]] const DeviceInfo& device() const final;
    [[nodiscard]] std::expected<void, core::Error>
    addObject(scene::ObjectId, std::shared_ptr<const scene::Mesh>, const glm::mat4&) final;
    [[nodiscard]] std::expected<RenderResult, core::Error> render(const CameraData&, Extent2D) final;

protected:
    // Creates VulkanDevice, FrameTargets (uniform buffer, query pool) and SceneAccel (empty
    // TLAS), then calls createPipeline(). Fails with NoCapableDevice when `requirements` are
    // not met by `deviceId`.
    [[nodiscard]] std::expected<void, core::Error>
    initBase(const VulkanInstance&, std::uint32_t deviceId, const BackendRequirements&,
             const DeviceSpec&);
    // Destroys pipeline (via destroyPipeline()), then SceneAccel, FrameTargets, VulkanDevice.
    void shutdownBase();

    // Hooks implemented by each backend.
    [[nodiscard]] virtual std::expected<void, core::Error> createPipeline() = 0;
    virtual void destroyPipeline() = 0;
    virtual void bindResources(vk::CommandBuffer) = 0;          // pipeline + descriptor set
    virtual void recordDispatch(vk::CommandBuffer, Extent2D) = 0;  // the measured command(s)
    [[nodiscard]] virtual vk::PipelineStageFlags2 dispatchStage() const = 0;  // for the barrier

    // Shared state available to backends.
    [[nodiscard]] VulkanDevice& vulkanDevice();
    [[nodiscard]] FrameTargets& targets();
    [[nodiscard]] SceneAccel& accel();
};
```

### `render()` recording order (identical for every Vulkan backend)

1. `targets().ensureExtent(extent)`; write `RtFrameUniforms` (camera inverses, TLAS / output /
   object-table addresses, extent, background `(0.1, 0.1, 0.1, 1)`); flush.
2. `cmd.begin`; `resetQueryPool(0, 2)`; `bindResources(cmd)`.
3. `writeTimestamp2(eAllCommands, q0)` → **`recordDispatch(cmd, extent)`** →
   `writeTimestamp2(eAllCommands, q1)`.
4. Buffer barrier (`dispatchStage()` / `eShaderStorageWrite` → `eCopy` / `eTransferRead`),
   `copyBuffer(output → readback)`, barrier to host read, `cmd.end`.
5. Submit with fence, wait, `getQueryPoolResults` (64-bit, wait), `gpuTimeMs = (q1 - q0) &
   mask * period / 1e6`, invalidate readback, return `FrameView` over the mapped readback.

Nothing but the backend's dispatch is between the timestamps (constitution IV).

## RT pipeline backend after the refactor (`render/vulkan_rt`)

`VulkanRtRenderer : VulkanRendererBase` keeps `RtPipeline`; `recordDispatch` = `traceRaysKHR`;
`dispatchStage` = `eRayTracingShaderKHR`. Public header unchanged.

## Ray query backend (`render/vulkan_rq`)

```cpp
namespace rtx::render::vulkan_rq {
[[nodiscard]] BackendRequirements requirements();   // = backendDescriptor(VulkanRayQuery).requirements
[[nodiscard]] std::expected<std::unique_ptr<Renderer>, core::Error>
createVulkanRqRenderer(const vulkan_common::VulkanInstance&, std::uint32_t deviceId);
}
```

- `name()` = `"Vulkan ray query"`.
- `RqPipeline`: descriptor set layout `{set 0, binding 0, uniform buffer, compute}`, pipeline
  layout without push constants, compute pipeline from `shaders/rq_normals/normals.comp`.
- `recordDispatch` = `dispatch(ceil(w / 8), ceil(h / 8), 1)`; `dispatchStage` = `eComputeShader`.
- Device spec: extensions `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`,
  `VK_KHR_deferred_host_operations`; features `accelerationStructure`, `rayQuery`,
  `bufferDeviceAddress`, `synchronization2`, `shaderInt64`.
- Output pixels follow the renderer contract of feature 001 rules 1–9 unchanged.

## Shader resource rule (both Vulkan backends)

Every buffer by device address; the TLAS by address; one shared uniform buffer
(`RtFrameUniforms`, declared once in `shaders/common/rt_uniforms.glsl`) as the only descriptor.
