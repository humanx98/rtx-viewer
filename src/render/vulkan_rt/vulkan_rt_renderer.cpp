#include "render/vulkan_rt/vulkan_rt_renderer.hpp"

#include "core/log.hpp"
#include "render/device_selection.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "render/vulkan_rt/acceleration_structures.hpp"
#include "render/vulkan_rt/frame_targets.hpp"
#include "render/vulkan_rt/rt_pipeline.hpp"

#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

namespace rtx::render::vulkan_rt {

namespace {

using vulkan_common::check;
using vulkan_common::Dispatch;
using vulkan_common::unwrap;
using vulkan_common::VulkanInstance;

constexpr glm::vec4 kBackgroundColor{0.1F, 0.1F, 0.1F, 1.0F};

class VulkanRtRenderer final : public Renderer {
public:
    VulkanRtRenderer() = default;
    VulkanRtRenderer(const VulkanRtRenderer&) = delete;
    VulkanRtRenderer& operator=(const VulkanRtRenderer&) = delete;
    VulkanRtRenderer(VulkanRtRenderer&&) = delete;
    VulkanRtRenderer& operator=(VulkanRtRenderer&&) = delete;
    ~VulkanRtRenderer() override { shutdown(); }

    [[nodiscard]] std::expected<void, core::Error> init(const VulkanInstance& instance,
                                                        std::uint32_t deviceId);

    [[nodiscard]] std::string_view name() const override { return "Vulkan RT pipeline"; }
    [[nodiscard]] const DeviceInfo& device() const override { return info_; }

    [[nodiscard]] std::expected<void, core::Error>
    addObject(scene::ObjectId id, std::shared_ptr<const scene::Mesh> mesh,
              const glm::mat4& placement) override;

    [[nodiscard]] std::expected<RenderResult, core::Error> render(const CameraData& camera,
                                                                  Extent2D extent) override;

private:
    [[nodiscard]] std::expected<void, core::Error> createDevice(const VulkanInstance& instance);
    void shutdown();

    DeviceInfo info_;
    vk::PhysicalDevice physicalDevice_;
    Dispatch dl_;
    vk::Device device_;
    std::uint32_t queueFamily_{0};
    vk::Queue queue_;
    VmaAllocator allocator_{nullptr};
    vk::CommandPool commandPool_;
    vk::CommandBuffer frameCommandBuffer_;
    vk::Fence frameFence_;

    float timestampPeriodNs_{1.0F};
    std::uint64_t timestampMask_{std::numeric_limits<std::uint64_t>::max()};

    FrameTargets targets_;
    SceneAccel accel_;
    RtPipeline pipeline_;
};

std::expected<void, core::Error> VulkanRtRenderer::createDevice(const VulkanInstance& instance) {
    // Queue family: graphics + compute with timestamp support.
    const auto families = physicalDevice_.getQueueFamilyProperties();
    std::optional<std::uint32_t> family;
    for (std::uint32_t i = 0; i < families.size(); ++i) {
        const auto needed = vk::QueueFlagBits::eGraphics | vk::QueueFlagBits::eCompute;
        if ((families[i].queueFlags & needed) == needed && families[i].timestampValidBits > 0) {
            family = i;
            break;
        }
    }
    if (!family) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               info_.name + ": no graphics+compute queue with timestamps");
    }
    queueFamily_ = *family;
    const std::uint32_t validBits = families[queueFamily_].timestampValidBits;
    timestampMask_ = validBits >= 64 ? std::numeric_limits<std::uint64_t>::max()
                                     : ((std::uint64_t{1} << validBits) - 1);
    timestampPeriodNs_ = physicalDevice_.getProperties().limits.timestampPeriod;

    const float priority = 1.0F;
    const vk::DeviceQueueCreateInfo queueInfo{{}, queueFamily_, 1, &priority};
    const std::array extensions = {
        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
        VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
        VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
    };

    vk::PhysicalDeviceRayTracingPipelineFeaturesKHR rtFeatures;
    rtFeatures.rayTracingPipeline = VK_TRUE;
    vk::PhysicalDeviceAccelerationStructureFeaturesKHR asFeatures;
    asFeatures.accelerationStructure = VK_TRUE;
    asFeatures.pNext = &rtFeatures;
    vk::PhysicalDeviceVulkan13Features vk13;
    vk13.synchronization2 = VK_TRUE;
    vk13.pNext = &asFeatures;
    vk::PhysicalDeviceVulkan12Features vk12;
    vk12.bufferDeviceAddress = VK_TRUE;
    vk12.pNext = &vk13;
    vk::PhysicalDeviceFeatures2 features2;
    features2.features.shaderInt64 = VK_TRUE;
    features2.pNext = &vk12;

    vk::DeviceCreateInfo info{{}, queueInfo, {}, extensions, nullptr};
    info.pNext = &features2;
    RTX_VK_ASSIGN(device_, unwrap(physicalDevice_.createDevice(info), "vkCreateDevice(rt)"));
    dl_.init(static_cast<VkInstance>(instance.impl().instance), instance.impl().getInstanceProcAddr,
             static_cast<VkDevice>(device_), VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr);
    queue_ = device_.getQueue(queueFamily_, 0, dl_);

    RTX_VK_ASSIGN(allocator_,
                  vulkan_common::createAllocator(instance.impl(), physicalDevice_, device_, dl_,
                                                 VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT));

    RTX_VK_ASSIGN(commandPool_,
                  unwrap(device_.createCommandPool(
                             vk::CommandPoolCreateInfo{
                                 vk::CommandPoolCreateFlagBits::eResetCommandBuffer, queueFamily_},
                             nullptr, dl_),
                         "vkCreateCommandPool(rt)"));
    RTX_VK_ASSIGN(
        const auto buffers,
        unwrap(device_.allocateCommandBuffers(
                   vk::CommandBufferAllocateInfo{commandPool_, vk::CommandBufferLevel::ePrimary, 1},
                   dl_),
               "vkAllocateCommandBuffers(rt)"));
    frameCommandBuffer_ = buffers.front();
    RTX_VK_ASSIGN(frameFence_, unwrap(device_.createFence(vk::FenceCreateInfo{}, nullptr, dl_),
                                      "vkCreateFence(rt)"));
    return {};
}

std::expected<void, core::Error> VulkanRtRenderer::init(const VulkanInstance& instance,
                                                        std::uint32_t deviceId) {
    physicalDevice_ = vulkan_common::physicalDeviceHandle(instance, deviceId);
    if (!physicalDevice_) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               std::format("Unknown device id {}", deviceId));
    }
    info_ = vulkan_common::queryDevice(physicalDevice_, deviceId);
    const auto candidates = evaluateDevices(std::span{&info_, 1}, requirements());
    if (!candidates.front().selectable) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               std::format("{}: {}", info_.name, candidates.front().reason));
    }

    RTX_VK_TRY(createDevice(instance));

    // Ray tracing / acceleration structure properties.
    vk::PhysicalDeviceAccelerationStructurePropertiesKHR asProps;
    vk::PhysicalDeviceRayTracingPipelinePropertiesKHR rtProps;
    rtProps.pNext = &asProps;
    vk::PhysicalDeviceProperties2 props2;
    props2.pNext = &rtProps;
    physicalDevice_.getProperties2(&props2);

    RTX_VK_TRY(targets_.create(
        FrameTargets::Context{.device = device_, .dispatch = &dl_, .allocator = allocator_}));
    RTX_VK_TRY(accel_.create(SceneAccel::Context{
        .device = device_,
        .dispatch = &dl_,
        .allocator = allocator_,
        .commandPool = commandPool_,
        .queue = queue_,
        .scratchAlignment = asProps.minAccelerationStructureScratchOffsetAlignment}));
    RTX_VK_TRY(pipeline_.create(
        RtPipeline::Context{.device = device_,
                            .dispatch = &dl_,
                            .allocator = allocator_,
                            .shaderGroupHandleSize = rtProps.shaderGroupHandleSize,
                            .shaderGroupHandleAlignment = rtProps.shaderGroupHandleAlignment,
                            .shaderGroupBaseAlignment = rtProps.shaderGroupBaseAlignment},
        targets_.uniforms().handle, sizeof(RtFrameUniforms)));

    core::logInfo("Renderer '{}' created on {}", name(), info_.name);
    return {};
}

void VulkanRtRenderer::shutdown() {
    if (!device_) {
        return;
    }
    (void)device_.waitIdle(dl_);
    pipeline_.destroy();
    accel_.destroy();
    targets_.destroy();
    if (frameFence_) {
        device_.destroyFence(frameFence_, nullptr, dl_);
        frameFence_ = vk::Fence{};
    }
    if (commandPool_) {
        device_.destroyCommandPool(commandPool_, nullptr, dl_);
        commandPool_ = vk::CommandPool{};
    }
    if (allocator_ != nullptr) {
        vmaDestroyAllocator(allocator_);
        allocator_ = nullptr;
    }
    device_.destroy(nullptr, dl_);
    device_ = vk::Device{};
}

std::expected<void, core::Error>
VulkanRtRenderer::addObject(scene::ObjectId /*id*/, std::shared_ptr<const scene::Mesh> mesh,
                            const glm::mat4& placement) {
    if (mesh == nullptr) {
        return core::makeError(core::ErrorCode::EmptyMesh, "null mesh");
    }
    return accel_.addObject(*mesh, placement);
}

std::expected<RenderResult, core::Error> VulkanRtRenderer::render(const CameraData& camera,
                                                                  Extent2D extent) {
    if (extent.pixelCount() == 0) {
        return core::makeError(core::ErrorCode::Vulkan, "render: zero extent");
    }
    // The previous frame has completed (we wait on its fence below before returning), so the
    // targets can be resized here.
    RTX_VK_TRY(targets_.ensureExtent(extent));

    // Shared uniforms for raygen, closest hit and miss.
    const RtFrameUniforms uniforms{
        .viewInverse = camera.viewInverse,
        .projInverse = camera.projInverse,
        .tlasAddress = accel_.tlasAddress(),
        .outputAddress = targets_.output().address,
        .objectsAddress = accel_.objectTableAddress(),
        .width = extent.width,
        .height = extent.height,
        .backgroundColor = kBackgroundColor,
    };
    std::memcpy(targets_.uniforms().mapped, &uniforms, sizeof(uniforms));
    RTX_VK_TRY(vulkan_common::flushBuffer(allocator_, targets_.uniforms(),
                                          "vmaFlushAllocation(rt uniforms)"));

    const vk::CommandBuffer cmd = frameCommandBuffer_;
    const vk::QueryPool pool = targets_.queryPool();
    (void)cmd.reset({}, dl_);
    RTX_VK_TRY(check(
        cmd.begin(vk::CommandBufferBeginInfo{vk::CommandBufferUsageFlagBits::eOneTimeSubmit}, dl_),
        "vkBeginCommandBuffer(rt)"));

    cmd.resetQueryPool(pool, 0, 2, dl_);
    cmd.bindPipeline(vk::PipelineBindPoint::eRayTracingKHR, pipeline_.pipeline(), dl_);
    cmd.bindDescriptorSets(vk::PipelineBindPoint::eRayTracingKHR, pipeline_.layout(), 0,
                           pipeline_.descriptorSet(), {}, dl_);

    // Measured region: the ray dispatch only (constitution, Principle IV).
    cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, pool, 0, dl_);
    cmd.traceRaysKHR(pipeline_.raygenRegion(), pipeline_.missRegion(), pipeline_.hitRegion(),
                     pipeline_.callableRegion(), extent.width, extent.height, 1, dl_);
    cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, pool, 1, dl_);

    // Output buffer -> readback buffer (outside the measured region).
    const vk::BufferMemoryBarrier2 toCopy{vk::PipelineStageFlagBits2::eRayTracingShaderKHR,
                                          vk::AccessFlagBits2::eShaderStorageWrite,
                                          vk::PipelineStageFlagBits2::eCopy,
                                          vk::AccessFlagBits2::eTransferRead,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          targets_.output().handle,
                                          0,
                                          VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, toCopy, {}}, dl_);
    cmd.copyBuffer(targets_.output().handle, targets_.readback().handle,
                   vk::BufferCopy{0, 0, targets_.output().size}, dl_);
    const vk::BufferMemoryBarrier2 toHost{vk::PipelineStageFlagBits2::eCopy,
                                          vk::AccessFlagBits2::eTransferWrite,
                                          vk::PipelineStageFlagBits2::eHost,
                                          vk::AccessFlagBits2::eHostRead,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          targets_.readback().handle,
                                          0,
                                          VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, toHost, {}}, dl_);
    RTX_VK_TRY(check(cmd.end(dl_), "vkEndCommandBuffer(rt)"));

    // Submit and wait: the frame is in CPU-visible memory when this returns.
    const vk::CommandBufferSubmitInfo cmdInfo{cmd};
    const vk::SubmitInfo2 submit{{}, {}, cmdInfo, {}};
    RTX_VK_TRY(check(device_.resetFences(frameFence_, dl_), "vkResetFences(rt)"));
    RTX_VK_TRY(check(queue_.submit2(submit, frameFence_, dl_), "vkQueueSubmit2(rt)"));
    RTX_VK_TRY(
        check(device_.waitForFences(frameFence_, VK_TRUE, UINT64_MAX, dl_), "vkWaitForFences(rt)"));

    std::array<std::uint64_t, 2> timestamps{};
    RTX_VK_TRY(check(device_.getQueryPoolResults(
                         pool, 0, 2, sizeof(timestamps), timestamps.data(), sizeof(std::uint64_t),
                         vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait, dl_),
                     "vkGetQueryPoolResults"));
    const std::uint64_t ticks = (timestamps[1] - timestamps[0]) & timestampMask_;
    const double gpuTimeMs =
        static_cast<double>(ticks) * static_cast<double>(timestampPeriodNs_) / 1.0e6;

    RTX_VK_TRY(vulkan_common::invalidateBuffer(allocator_, targets_.readback(),
                                               "vmaInvalidateAllocation(readback)"));
    const auto* pixels = static_cast<const glm::vec4*>(targets_.readback().mapped);
    return RenderResult{
        .frame = FrameView{.extent = extent,
                           .pixels = std::span<const glm::vec4>{pixels, extent.pixelCount()}},
        .gpuTimeMs = gpuTimeMs,
    };
}

}  // namespace

BackendRequirements requirements() {
    return BackendRequirements{
        .minApiVersion = makeApiVersion(1, 3),
        .required =
            DeviceCapabilities::AccelerationStructure | DeviceCapabilities::RayTracingPipeline |
            DeviceCapabilities::BufferDeviceAddress | DeviceCapabilities::DeferredHostOperations |
            DeviceCapabilities::Synchronization2 | DeviceCapabilities::ShaderInt64 |
            DeviceCapabilities::Timestamps,
    };
}

std::expected<std::unique_ptr<Renderer>, core::Error>
createVulkanRtRenderer(const VulkanInstance& instance, std::uint32_t deviceId) {
    auto renderer = std::make_unique<VulkanRtRenderer>();
    RTX_VK_TRY(renderer->init(instance, deviceId));
    return renderer;
}

}  // namespace rtx::render::vulkan_rt
