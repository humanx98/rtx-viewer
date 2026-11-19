#include "app/backends.hpp"

#include "render/vulkan_rq/vulkan_rq_renderer.hpp"
#include "render/vulkan_rt/vulkan_rt_renderer.hpp"
#ifdef RTX_HAVE_HIPRT
#include "render/hiprt/hiprt_renderer.hpp"
#endif

namespace rtx::app {

std::vector<render::BackendDeviceList>
enumerateBackendDeviceLists(const render::vulkan_common::VulkanInstance& instance) {
    std::vector<render::BackendDeviceList> lists;
    const auto vulkanDevices = instance.devices();
    lists.push_back(render::BackendDeviceList{.id = render::BackendId::VulkanRtPipeline,
                                              .devices = vulkanDevices,
                                              .unavailableReason = {}});
    lists.push_back(render::BackendDeviceList{.id = render::BackendId::VulkanRayQuery,
                                              .devices = vulkanDevices,
                                              .unavailableReason = {}});
#ifdef RTX_HAVE_HIPRT
    render::BackendDeviceList hiprtList{
        .id = render::BackendId::Hiprt, .devices = {}, .unavailableReason = {}};
    if (auto devices = render::hiprt::enumerateHipDevices(); devices) {
        hiprtList.devices = std::move(*devices);
    } else {
        hiprtList.unavailableReason = devices.error().message;
    }
    lists.push_back(std::move(hiprtList));
#endif
    return lists;
}

std::expected<std::unique_ptr<render::Renderer>, core::Error>
createRenderer(render::BackendId backend, const render::vulkan_common::VulkanInstance& instance,
               std::uint32_t deviceId) {
    switch (backend) {
    case render::BackendId::VulkanRtPipeline:
        return render::vulkan_rt::createVulkanRtRenderer(instance, deviceId);
    case render::BackendId::VulkanRayQuery:
        return render::vulkan_rq::createVulkanRqRenderer(instance, deviceId);
#ifdef RTX_HAVE_HIPRT
    case render::BackendId::Hiprt:
        return render::hiprt::createHiprtRenderer(deviceId);
#endif
    }
    return core::makeError(core::ErrorCode::NoCapableDevice, "unknown backend");
}

bool backendNeedsPreparation(render::BackendId backend) {
#ifdef RTX_HAVE_HIPRT
    if (backend == render::BackendId::Hiprt) {
        return !render::hiprt::kernelCacheWarm();
    }
#endif
    (void)backend;
    return false;
}

}  // namespace rtx::app
