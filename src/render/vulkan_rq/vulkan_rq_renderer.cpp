#include "render/vulkan_rq/vulkan_rq_renderer.hpp"

#include "render/backend_registry.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "render/vulkan_common/vulkan_renderer_base.hpp"
#include "render/vulkan_rq/rq_pipeline.hpp"

namespace rtx::render::vulkan_rq {

namespace {

using vulkan_common::DeviceSpec;
using vulkan_common::VulkanInstance;
using vulkan_common::VulkanRendererBase;

constexpr std::uint32_t kWorkgroupSize = 8;  // matches local_size in normals.comp

class VulkanRqRenderer final : public VulkanRendererBase {
public:
    VulkanRqRenderer() = default;
    VulkanRqRenderer(const VulkanRqRenderer&) = delete;
    VulkanRqRenderer& operator=(const VulkanRqRenderer&) = delete;
    VulkanRqRenderer(VulkanRqRenderer&&) = delete;
    VulkanRqRenderer& operator=(VulkanRqRenderer&&) = delete;
    ~VulkanRqRenderer() override { shutdownBase(); }

    [[nodiscard]] std::string_view name() const override { return "Vulkan ray query"; }

    [[nodiscard]] std::expected<void, core::Error> init(const VulkanInstance& instance,
                                                        std::uint32_t deviceId) {
        vk::PhysicalDeviceRayQueryFeaturesKHR rqFeatures;
        rqFeatures.rayQuery = VK_TRUE;
        vk::PhysicalDeviceAccelerationStructureFeaturesKHR asFeatures;
        asFeatures.accelerationStructure = VK_TRUE;
        asFeatures.pNext = &rqFeatures;

        const DeviceSpec spec{
            .extensions = {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                           VK_KHR_RAY_QUERY_EXTENSION_NAME,
                           VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME},
            .featureChain = &asFeatures,
        };
        return initBase(instance, deviceId, requirements(), spec);
    }

protected:
    [[nodiscard]] std::expected<void, core::Error> createPipeline() override {
        return pipeline_.create(
            RqPipeline::Context{.physicalDevice = vulkanDevice().physicalDevice(),
                                .device = vulkanDevice().device(),
                                .dispatch = &vulkanDevice().dispatch(),
                                .allocator = vulkanDevice().allocator()},
            targets().uniforms().handle, sizeof(vulkan_common::RtFrameUniforms));
    }

    void destroyPipeline() override { pipeline_.destroy(); }

    void bindResources(vk::CommandBuffer cmd) override {
        const auto& d = vulkanDevice().dispatch();
        cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pipeline_.pipeline(), d);
        cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, pipeline_.layout(), 0,
                               pipeline_.descriptorSet(), {}, d);
    }

    void recordDispatch(vk::CommandBuffer cmd, Extent2D extent) override {
        cmd.dispatch((extent.width + kWorkgroupSize - 1) / kWorkgroupSize,
                     (extent.height + kWorkgroupSize - 1) / kWorkgroupSize, 1,
                     vulkanDevice().dispatch());
    }

    [[nodiscard]] vk::PipelineStageFlags2 dispatchStage() const override {
        return vk::PipelineStageFlagBits2::eComputeShader;
    }

private:
    RqPipeline pipeline_;
};

}  // namespace

BackendRequirements requirements() {
    return backendDescriptor(BackendId::VulkanRayQuery).requirements;
}

std::expected<std::unique_ptr<Renderer>, core::Error>
createVulkanRqRenderer(const VulkanInstance& instance, std::uint32_t deviceId) {
    auto renderer = std::make_unique<VulkanRqRenderer>();
    RTX_VK_TRY(renderer->init(instance, deviceId));
    return renderer;
}

}  // namespace rtx::render::vulkan_rq
