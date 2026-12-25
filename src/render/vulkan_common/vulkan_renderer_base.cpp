#include "render/vulkan_common/vulkan_renderer_base.hpp"

#include "core/log.hpp"
#include "render/device_selection.hpp"

#include <array>
#include <cstring>
#include <span>
#include <vector>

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
    if (initialized_) {
        detachSharedFrame();
    }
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
VulkanRendererBase::addMesh(scene::MeshId id, std::shared_ptr<const scene::Mesh> mesh) {
    if (mesh == nullptr) {
        return core::makeError(core::ErrorCode::EmptyMesh, "null mesh");
    }
    RTX_VK_TRY(waitSubmitted());  // the only user of the acceleration structures
    return accel_.addMesh(id, *mesh);
}

std::expected<void, core::Error> VulkanRendererBase::removeMesh(scene::MeshId id) {
    RTX_VK_TRY(waitSubmitted());
    return accel_.removeMesh(id);
}

std::expected<void, core::Error>
VulkanRendererBase::addInstances(std::span<const MeshInstance> instances) {
    RTX_VK_TRY(waitSubmitted());
    return accel_.addInstances(instances);
}

std::expected<void, core::Error>
VulkanRendererBase::setInstances(std::span<const MeshInstance> instances) {
    RTX_VK_TRY(waitSubmitted());
    return accel_.setInstances(instances);
}

std::expected<void, core::Error> VulkanRendererBase::removeInstance(scene::InstanceId id) {
    RTX_VK_TRY(waitSubmitted());
    return accel_.removeInstance(id);
}

std::expected<void, core::Error> VulkanRendererBase::setPlacement(scene::InstanceId id,
                                                                  const glm::mat4& placement) {
    RTX_VK_TRY(waitSubmitted());
    return accel_.setPlacement(id, placement);
}

std::expected<void, core::Error>
VulkanRendererBase::attachSharedFrame(std::span<const SharedFrameHandle> slots) {
    detachSharedFrame();
    if (!device_.interop().exportMemory()) {
        for (SharedFrameHandle h : slots) {  // nothing imports them: close
            core::closeNativeHandle(h.memory);
            core::closeNativeHandle(h.renderDone);
            core::closeNativeHandle(h.readDone);
        }
        return core::makeError(core::ErrorCode::Interop,
                               "import failed: " + device_.interop().missing());
    }
    RTX_VK_TRY(
        imported_.import(device_.physicalDevice(), device_.device(), device_.dispatch(), slots));
    targets_.attach(&imported_);
    return {};
}

void VulkanRendererBase::detachSharedFrame() {
    if (!device_) {
        return;
    }
    if (auto waited = waitSubmitted(); !waited) {
        core::logWarn("{}", waited.error().message);
    }
    (void)device_.device().waitIdle(device_.dispatch());
    targets_.detach();
    imported_.destroy();
}

std::expected<void, core::Error> VulkanRendererBase::waitSubmitted() {
    if (!submitted_) {
        return {};
    }
    submitted_ = false;
    const Dispatch& d = device_.dispatch();
    const vk::Device dev = device_.device();
    RTX_VK_TRY(
        check(dev.waitForFences(frameFence_, VK_TRUE, UINT64_MAX, d), "vkWaitForFences(frame)"));
    std::array<std::uint64_t, 2> timestamps{};
    RTX_VK_TRY(check(
        dev.getQueryPoolResults(targets_.queryPool(), 0, 2, sizeof(timestamps), timestamps.data(),
                                sizeof(std::uint64_t),
                                vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait, d),
        "vkGetQueryPoolResults"));
    const std::uint64_t ticks = (timestamps[1] - timestamps[0]) & device_.timestampMask();
    lastGpuTimeMs_ =
        static_cast<double>(ticks) * static_cast<double>(device_.timestampPeriodNs()) / 1.0e6;
    return {};
}

std::expected<RenderResult, core::Error>
VulkanRendererBase::render(const CameraData& camera, Extent2D extent, const FrameSync* sync) {
    if (!initialized_) {
        return core::makeError(core::ErrorCode::Vulkan, "renderer not initialized");
    }
    if (extent.width == 0 || extent.height == 0) {
        return core::makeError(core::ErrorCode::Vulkan, "render: empty extent");
    }
    const Dispatch& d = device_.dispatch();
    const vk::Device dev = device_.device();

    // A pipelined frame may still be in flight: its completion is this call's first step
    // (the command buffer and fence are reused).
    RTX_VK_TRY(waitSubmitted());

    const bool onGpu = sync != nullptr;
    if (onGpu && (!targets_.attached() || sync->slot >= imported_.slotCount())) {
        return core::makeError(core::ErrorCode::Interop, "render: no shared frame attached");
    }
    if (onGpu && imported_.slot(sync->slot).extent != extent) {
        return core::makeError(core::ErrorCode::Interop, "render: shared frame size mismatch");
    }
    if (onGpu && sync->gpuSync && !imported_.hasSemaphores()) {
        return core::makeError(core::ErrorCode::Interop, "render: no shared semaphores");
    }
    vk::Buffer outputBuffer;
    vk::DeviceAddress outputAddress = 0;
    if (onGpu) {
        outputBuffer = imported_.slot(sync->slot).buffer;
        outputAddress = imported_.slot(sync->slot).address;
    } else {
        // The previous frame has completed, so the targets can be resized here.
        RTX_VK_TRY(targets_.ensureExtent(extent));
        outputBuffer = targets_.output().handle;
        outputAddress = targets_.output().address;
    }

    // Shared uniforms for every stage of the backend.
    const RtFrameUniforms uniforms{
        .viewInverse = camera.viewInverse,
        .projInverse = camera.projInverse,
        .tlasAddress = accel_.tlasAddress(),
        .outputAddress = outputAddress,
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

    if (onGpu) {
        // Hand the slot to the viewport's device (release to external; the handover is
        // ordered by the semaphores or by the CPU wait, outside the measured region).
        const vk::BufferMemoryBarrier2 release{dispatchStage(),
                                               vk::AccessFlagBits2::eShaderStorageWrite,
                                               vk::PipelineStageFlagBits2::eAllCommands,
                                               vk::AccessFlagBits2::eMemoryRead,
                                               device_.queueFamily(),
                                               VK_QUEUE_FAMILY_EXTERNAL,
                                               outputBuffer,
                                               0,
                                               VK_WHOLE_SIZE};
        cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, release, {}}, d);
    } else {
        // Output buffer -> readback buffer (outside the measured region).
        const vk::BufferMemoryBarrier2 toCopy{dispatchStage(),
                                              vk::AccessFlagBits2::eShaderStorageWrite,
                                              vk::PipelineStageFlagBits2::eCopy,
                                              vk::AccessFlagBits2::eTransferRead,
                                              VK_QUEUE_FAMILY_IGNORED,
                                              VK_QUEUE_FAMILY_IGNORED,
                                              outputBuffer,
                                              0,
                                              VK_WHOLE_SIZE};
        cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, toCopy, {}}, d);
        cmd.copyBuffer(outputBuffer, targets_.readback().handle,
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
    }
    RTX_VK_TRY(check(cmd.end(d), "vkEndCommandBuffer(frame)"));

    // Submit: on the GPU path with a shared semaphore, wait for the viewport's read of this
    // slot's previous frame and signal this frame's completion.
    std::vector<vk::SemaphoreSubmitInfo> waits;
    std::vector<vk::SemaphoreSubmitInfo> signals;
    if (onGpu && sync->gpuSync) {
        const std::uint64_t previous = sync->frameNumber >= imported_.slotCount()
                                           ? sync->frameNumber - imported_.slotCount()
                                           : 0;
        waits.emplace_back(imported_.readDone(), previous, dispatchStage());
        signals.emplace_back(imported_.renderDone(), sync->frameNumber,
                             vk::PipelineStageFlagBits2::eAllCommands);
    }
    const vk::CommandBufferSubmitInfo cmdInfo{cmd};
    const vk::SubmitInfo2 submit{{}, waits, cmdInfo, signals};
    RTX_VK_TRY(check(dev.resetFences(frameFence_, d), "vkResetFences(frame)"));
    RTX_VK_TRY(check(device_.queue().submit2(submit, frameFence_, d), "vkQueueSubmit2(frame)"));
    submitted_ = true;

    if (onGpu && sync->pipelined) {
        // No CPU wait: the time reported is the previous frame's (read at the top).
        return RenderResult{.frame = FrameView{.extent = extent, .pixels = {}},
                            .gpuTimeMs = lastGpuTimeMs_,
                            .onGpu = true,
                            .slot = sync->slot,
                            .frameNumber = sync->frameNumber};
    }
    RTX_VK_TRY(waitSubmitted());
    if (onGpu) {
        return RenderResult{.frame = FrameView{.extent = extent, .pixels = {}},
                            .gpuTimeMs = lastGpuTimeMs_,
                            .onGpu = true,
                            .slot = sync->slot,
                            .frameNumber = sync->frameNumber};
    }

    RTX_VK_TRY(invalidateBuffer(device_.allocator(), targets_.readback(),
                                "vmaInvalidateAllocation(readback)"));
    const auto* pixels = static_cast<const glm::vec4*>(targets_.readback().mapped);
    return RenderResult{
        .frame = FrameView{.extent = extent,
                           .pixels = std::span<const glm::vec4>{pixels, extent.pixelCount()}},
        .gpuTimeMs = lastGpuTimeMs_,
        .onGpu = false,
        .slot = 0,
        .frameNumber = 0,
    };
}

}  // namespace rtx::render::vulkan_common
