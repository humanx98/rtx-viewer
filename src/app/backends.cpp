#include "app/backends.hpp"

#include "render/vulkan_rq/vulkan_rq_renderer.hpp"
#include "render/vulkan_rt/vulkan_rt_renderer.hpp"

namespace rtx::app {

std::expected<std::unique_ptr<render::Renderer>, core::Error>
createRenderer(render::BackendId backend, const render::vulkan_common::VulkanInstance& instance,
               std::uint32_t deviceId) {
    switch (backend) {
    case render::BackendId::VulkanRtPipeline:
        return render::vulkan_rt::createVulkanRtRenderer(instance, deviceId);
    case render::BackendId::VulkanRayQuery:
        return render::vulkan_rq::createVulkanRqRenderer(instance, deviceId);
    }
    return core::makeError(core::ErrorCode::NoCapableDevice, "unknown backend");
}

}  // namespace rtx::app
