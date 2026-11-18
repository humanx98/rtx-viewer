#include "render/vulkan_rt/vulkan_rt_renderer.hpp"

#include "render/backend_registry.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "render/vulkan_common/vulkan_renderer_base.hpp"
#include "render/vulkan_rt/rt_pipeline.hpp"

#include <array>

namespace rtx::render::vulkan_rt {

namespace {

using vulkan_common::DeviceSpec;
using vulkan_common::VulkanInstance;
using vulkan_common::VulkanRendererBase;

class VulkanRtRenderer final : public VulkanRendererBase {
public:
    VulkanRtRenderer() = default;
    VulkanRtRenderer(const VulkanRtRenderer&) = delete;
    VulkanRtRenderer& operator=(const VulkanRtRenderer&) = delete;
    VulkanRtRenderer(VulkanRtRenderer&&) = delete;
    VulkanRtRenderer& operator=(VulkanRtRenderer&&) = delete;
    ~VulkanRtRenderer() override { shutdownBase(); }

    [[nodiscard]] std::string_view name() const override { return "Vulkan RT pipeline"; }

    [[nodiscard]] std::expected<void, core::Error> init(const VulkanInstance& instance,
                                                        std::uint32_t deviceId) {
        vk::PhysicalDeviceRayTracingPipelineFeaturesKHR rtFeatures;
        rtFeatures.rayTracingPipeline = VK_TRUE;
        vk::PhysicalDeviceAccelerationStructureFeaturesKHR asFeatures;
        asFeatures.accelerationStructure = VK_TRUE;
        asFeatures.pNext = &rtFeatures;

        const DeviceSpec spec{
            .extensions = {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                           VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
                           VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME},
            .featureChain = &asFeatures,
        };
        return initBase(instance, deviceId, requirements(), spec);
    }

protected:
    [[nodiscard]] std::expected<void, core::Error> createPipeline() override {
        const auto& props = vulkanDevice().rayTracingPipelineProperties();
        return pipeline_.create(
            RtPipeline::Context{.device = vulkanDevice().device(),
                                .dispatch = &vulkanDevice().dispatch(),
                                .allocator = vulkanDevice().allocator(),
                                .shaderGroupHandleSize = props.shaderGroupHandleSize,
                                .shaderGroupHandleAlignment = props.shaderGroupHandleAlignment,
                                .shaderGroupBaseAlignment = props.shaderGroupBaseAlignment},
            targets().uniforms().handle, sizeof(vulkan_common::RtFrameUniforms));
    }

    void destroyPipeline() override { pipeline_.destroy(); }

    void bindResources(vk::CommandBuffer cmd) override {
        const auto& d = vulkanDevice().dispatch();
        cmd.bindPipeline(vk::PipelineBindPoint::eRayTracingKHR, pipeline_.pipeline(), d);
        cmd.bindDescriptorSets(vk::PipelineBindPoint::eRayTracingKHR, pipeline_.layout(), 0,
                               pipeline_.descriptorSet(), {}, d);
    }

    void recordDispatch(vk::CommandBuffer cmd, Extent2D extent) override {
        cmd.traceRaysKHR(pipeline_.raygenRegion(), pipeline_.missRegion(), pipeline_.hitRegion(),
                         pipeline_.callableRegion(), extent.width, extent.height, 1,
                         vulkanDevice().dispatch());
    }

    [[nodiscard]] vk::PipelineStageFlags2 dispatchStage() const override {
        return vk::PipelineStageFlagBits2::eRayTracingShaderKHR;
    }

private:
    RtPipeline pipeline_;
};

}  // namespace

BackendRequirements requirements() {
    return backendDescriptor(BackendId::VulkanRtPipeline).requirements;
}

std::expected<std::unique_ptr<Renderer>, core::Error>
createVulkanRtRenderer(const VulkanInstance& instance, std::uint32_t deviceId) {
    auto renderer = std::make_unique<VulkanRtRenderer>();
    RTX_VK_TRY(renderer->init(instance, deviceId));
    return renderer;
}

}  // namespace rtx::render::vulkan_rt
