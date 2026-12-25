#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/frame_targets.hpp"
#include "render/vulkan_common/imported_frame.hpp"
#include "render/vulkan_common/scene_accel.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "render/vulkan_common/vulkan_device.hpp"

#include <cstdint>
#include <expected>
#include <memory>

namespace rtx::render::vulkan_common {

// Shared skeleton of every Vulkan backend: owns the device, the frame targets and the scene
// acceleration structures, and records the frame identically for all backends. Only the
// backend's dispatch is recorded between the two timestamps, so the measurement scope is the
// same by construction (constitution, Principle IV). See
// specs/002-vulkan-ray-query-backend/contracts/vulkan-renderer-base.md.
class VulkanRendererBase : public Renderer {
public:
    [[nodiscard]] const DeviceInfo& device() const final { return info_; }

    [[nodiscard]] std::expected<void, core::Error>
    addMesh(scene::MeshId id, std::shared_ptr<const scene::Mesh> mesh) final;
    [[nodiscard]] std::expected<void, core::Error> removeMesh(scene::MeshId id) final;
    [[nodiscard]] std::expected<void, core::Error>
    addInstances(std::span<const MeshInstance> instances) final;
    [[nodiscard]] std::expected<void, core::Error>
    setInstances(std::span<const MeshInstance> instances) final;
    [[nodiscard]] std::expected<void, core::Error> removeInstance(scene::InstanceId id) final;
    [[nodiscard]] std::expected<void, core::Error> setPlacement(scene::InstanceId id,
                                                                const glm::mat4& placement) final;

    [[nodiscard]] std::expected<RenderResult, core::Error>
    render(const CameraData& camera, Extent2D extent, const FrameSync* sync) final;
    [[nodiscard]] std::expected<void, core::Error>
    attachSharedFrame(std::span<const SharedFrameHandle> slots) final;
    void detachSharedFrame() final;

    VulkanRendererBase(const VulkanRendererBase&) = delete;
    VulkanRendererBase& operator=(const VulkanRendererBase&) = delete;
    VulkanRendererBase(VulkanRendererBase&&) = delete;
    VulkanRendererBase& operator=(VulkanRendererBase&&) = delete;
    ~VulkanRendererBase() override = default;  // derived destructors call shutdownBase()

protected:
    VulkanRendererBase() = default;

    // Creates the device, frame targets and an empty TLAS, then createPipeline(). Fails with
    // NoCapableDevice when `requirements` are not met by `deviceId`.
    [[nodiscard]] std::expected<void, core::Error> initBase(const VulkanInstance& instance,
                                                            std::uint32_t deviceId,
                                                            const BackendRequirements& requirements,
                                                            const DeviceSpec& spec);
    // Waits for the device, then destroys pipeline (destroyPipeline()), accel, targets, device.
    void shutdownBase();

    // Backend hooks.
    [[nodiscard]] virtual std::expected<void, core::Error> createPipeline() = 0;
    virtual void destroyPipeline() = 0;
    virtual void bindResources(vk::CommandBuffer cmd) = 0;                    // pipeline + set
    virtual void recordDispatch(vk::CommandBuffer cmd, Extent2D extent) = 0;  // measured
    [[nodiscard]] virtual vk::PipelineStageFlags2 dispatchStage() const = 0;  // barrier src

    [[nodiscard]] VulkanDevice& vulkanDevice() noexcept { return device_; }
    [[nodiscard]] const ImportedFrame& importedFrame() const noexcept { return imported_; }
    [[nodiscard]] FrameTargets& targets() noexcept { return targets_; }
    [[nodiscard]] SceneAccel& accel() noexcept { return accel_; }

private:
    DeviceInfo info_;
    VulkanDevice device_;
    FrameTargets targets_;
    SceneAccel accel_;
    vk::CommandBuffer frameCommandBuffer_;
    vk::Fence frameFence_;
    bool initialized_{false};

    // GPU frame path state.
    ImportedFrame imported_;
    bool submitted_{false};      // a pipelined submit is outstanding on frameFence_
    double lastGpuTimeMs_{0.0};  // trace time of the last completed frame
    [[nodiscard]] std::expected<void, core::Error> waitSubmitted();
};

}  // namespace rtx::render::vulkan_common
