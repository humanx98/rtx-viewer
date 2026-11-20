#include "render/vulkan_common/vulkan_renderer_base.hpp"

#include "core/log.hpp"
#include "render/device_selection.hpp"

#include <array>
#include <cstring>
#include <span>

namespace rtx::render::vulkan_common {

namespace {

constexpr glm::vec4 kBackgroundColor{0.1F, 0.1F, 0.1F, 1.0F};

}  // namespace

std::expected<void, core::Error>
VulkanRendererBase::initBase(const VulkanInstance& instance, std::uint32_t deviceId,
                             const BackendRequirements& requirements, const DeviceSpec& spec) {
    const vk::PhysicalDevice physicalDevice = physicalDeviceHandle(instance, deviceId);
    if (!physicalDevice) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               std::format("Unknown device id {}", deviceId));
    }
    info_ = queryDevice(physicalDevice, deviceId);
    const auto candidates = evaluateDevices(std::span{&info_, 1}, requirements);
    if (!candidates.front().selectable) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               std::format("{}: {}", info_.name, candidates.front().reason));
    }

    RTX_VK_TRY(device_.create(instance, info_, spec));
    const Dispatch& d = device_.dispatch();

    RTX_VK_ASSIGN(const auto buffers,
                  unwrap(device_.device().allocateCommandBuffers(
                             vk::CommandBufferAllocateInfo{device_.commandPool(),
                                                           vk::CommandBufferLevel::ePrimary, 1},
                             d),
                         "vkAllocateCommandBuffers(frame)"));
    frameCommandBuffer_ = buffers.front();
    RTX_VK_ASSIGN(frameFence_,
                  unwrap(device_.device().createFence(vk::FenceCreateInfo{}, nullptr, d),
                         "vkCreateFence(frame)"));

    RTX_VK_TRY(targets_.create(FrameTargets::Context{
        .device = device_.device(), .dispatch = &d, .allocator = device_.allocator()}));
    RTX_VK_TRY(accel_.create(SceneAccel::Context{
        .device = device_.device(),
        .dispatch = &d,
        .allocator = device_.allocator(),
        .commandPool = device_.commandPool(),
        .queue = device_.queue(),
        .scratchAlignment = device_.accelerationStructureProperties()
                                .minAccelerationStructureScratchOffsetAlignment}));
    RTX_VK_TRY(createPipeline());
    initialized_ = true;
    core::logInfo("Renderer '{}' created on {}", name(), info_.name);
    return {};
}

void VulkanRendererBase::shutdownBase() {
    if (!device_) {
        return;
    }
    const Dispatch& d = device_.dispatch();
    (void)device_.device().waitIdle(d);
    destroyPipeline();
    accel_.destroy();
    targets_.destroy();
    if (frameFence_) {
        device_.device().destroyFence(frameFence_, nullptr, d);
        frameFence_ = vk::Fence{};
    }
    frameCommandBuffer_ = vk::CommandBuffer{};  // freed with the pool
    device_.destroy();
    initialized_ = false;
}

std::expected<void, core::Error>
VulkanRendererBase::addObject(scene::ObjectId /*id*/, std::shared_ptr<const scene::Mesh> mesh,
                              const glm::mat4& placement) {
    if (mesh == nullptr) {
        return core::makeError(core::ErrorCode::EmptyMesh, "null mesh");
    }
    return accel_.addObject(*mesh, placement);
}

std::expected<void, core::Error>
VulkanRendererBase::attachSharedFrame(std::span<const SharedFrameHandle> /*slots*/) {
    return core::makeError(core::ErrorCode::Interop, "not implemented");
}

void VulkanRendererBase::detachSharedFrame() {}

std::expected<RenderResult, core::Error>
VulkanRendererBase::render(const CameraData& camera, Extent2D extent, const FrameSync* /*sync*/) {
    if (extent.pixelCount() == 0) {
        return core::makeError(core::ErrorCode::Vulkan, "render: zero extent");
    }
    const Dispatch& d = device_.dispatch();
    const vk::Device dev = device_.device();

    // The previous frame has completed (we wait on its fence before returning), so the targets
    // can be resized here.
    RTX_VK_TRY(targets_.ensureExtent(extent));

    // Shared uniforms for every stage of the backend.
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
    RTX_VK_TRY(
        flushBuffer(device_.allocator(), targets_.uniforms(), "vmaFlushAllocation(rt uniforms)"));

    const vk::CommandBuffer cmd = frameCommandBuffer_;
    const vk::QueryPool pool = targets_.queryPool();
    (void)cmd.reset({}, d);
    RTX_VK_TRY(check(
        cmd.begin(vk::CommandBufferBeginInfo{vk::CommandBufferUsageFlagBits::eOneTimeSubmit}, d),
        "vkBeginCommandBuffer(frame)"));

    cmd.resetQueryPool(pool, 0, 2, d);
    bindResources(cmd);

    // Measured region: the backend's ray dispatch only (constitution, Principle IV).
    cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, pool, 0, d);
    recordDispatch(cmd, extent);
    cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, pool, 1, d);

    // Output buffer -> readback buffer (outside the measured region).
    const vk::BufferMemoryBarrier2 toCopy{dispatchStage(),
                                          vk::AccessFlagBits2::eShaderStorageWrite,
                                          vk::PipelineStageFlagBits2::eCopy,
                                          vk::AccessFlagBits2::eTransferRead,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          targets_.output().handle,
                                          0,
                                          VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, toCopy, {}}, d);
    cmd.copyBuffer(targets_.output().handle, targets_.readback().handle,
                   vk::BufferCopy{0, 0, targets_.output().size}, d);
    const vk::BufferMemoryBarrier2 toHost{vk::PipelineStageFlagBits2::eCopy,
                                          vk::AccessFlagBits2::eTransferWrite,
                                          vk::PipelineStageFlagBits2::eHost,
                                          vk::AccessFlagBits2::eHostRead,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          targets_.readback().handle,
                                          0,
                                          VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, toHost, {}}, d);
    RTX_VK_TRY(check(cmd.end(d), "vkEndCommandBuffer(frame)"));

    // Submit and wait: the frame is in CPU-visible memory when this returns.
    const vk::CommandBufferSubmitInfo cmdInfo{cmd};
    const vk::SubmitInfo2 submit{{}, {}, cmdInfo, {}};
    RTX_VK_TRY(check(dev.resetFences(frameFence_, d), "vkResetFences(frame)"));
    RTX_VK_TRY(check(device_.queue().submit2(submit, frameFence_, d), "vkQueueSubmit2(frame)"));
    RTX_VK_TRY(
        check(dev.waitForFences(frameFence_, VK_TRUE, UINT64_MAX, d), "vkWaitForFences(frame)"));

    std::array<std::uint64_t, 2> timestamps{};
    RTX_VK_TRY(check(dev.getQueryPoolResults(
                         pool, 0, 2, sizeof(timestamps), timestamps.data(), sizeof(std::uint64_t),
                         vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait, d),
                     "vkGetQueryPoolResults"));
    const std::uint64_t ticks = (timestamps[1] - timestamps[0]) & device_.timestampMask();
    const double gpuTimeMs =
        static_cast<double>(ticks) * static_cast<double>(device_.timestampPeriodNs()) / 1.0e6;

    RTX_VK_TRY(invalidateBuffer(device_.allocator(), targets_.readback(),
                                "vmaInvalidateAllocation(readback)"));
    const auto* pixels = static_cast<const glm::vec4*>(targets_.readback().mapped);
    return RenderResult{
        .frame = FrameView{.extent = extent,
                           .pixels = std::span<const glm::vec4>{pixels, extent.pixelCount()}},
        .gpuTimeMs = gpuTimeMs,
    };
}

}  // namespace rtx::render::vulkan_common
