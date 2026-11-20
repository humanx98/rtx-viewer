#include "render/vulkan_common/vulkan_device.hpp"

#include <optional>

namespace rtx::render::vulkan_common {

VulkanDevice::~VulkanDevice() {
    destroy();
}

std::expected<void, core::Error> VulkanDevice::create(const VulkanInstance& instance,
                                                      const DeviceInfo& info,
                                                      const DeviceSpec& spec) {
    physicalDevice_ = physicalDeviceHandle(instance, info.id);
    if (!physicalDevice_) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               std::format("Unknown device id {}", info.id));
    }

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
                               info.name + ": no graphics+compute queue with timestamps");
    }
    queueFamily_ = *family;
    const std::uint32_t validBits = families[queueFamily_].timestampValidBits;
    timestampMask_ = validBits >= 64 ? std::numeric_limits<std::uint64_t>::max()
                                     : ((std::uint64_t{1} << validBits) - 1);
    timestampPeriodNs_ = physicalDevice_.getProperties().limits.timestampPeriod;

    // Baseline features shared by every Vulkan renderer, then the backend's chain.
    vk::PhysicalDeviceVulkan13Features vk13;
    vk13.synchronization2 = VK_TRUE;
    vk13.pNext = spec.featureChain;
    vk::PhysicalDeviceVulkan12Features vk12;
    vk12.bufferDeviceAddress = VK_TRUE;
    vk12.timelineSemaphore = VK_TRUE;  // GPU frame path handover (core 1.2)
    vk12.pNext = &vk13;
    vk::PhysicalDeviceFeatures2 features2;
    features2.features.shaderInt64 = VK_TRUE;
    features2.pNext = &vk12;

    // Optional interop extensions of the GPU frame path (feature 005).
    std::vector<const char*> extensions = spec.extensions;
    interop_ = queryInteropExtensions(physicalDevice_, extensions);

    const float priority = 1.0F;
    const vk::DeviceQueueCreateInfo queueInfo{{}, queueFamily_, 1, &priority};
    vk::DeviceCreateInfo createInfo{{}, queueInfo, {}, extensions, nullptr};
    createInfo.pNext = &features2;
    RTX_VK_ASSIGN(device_, unwrap(physicalDevice_.createDevice(createInfo), "vkCreateDevice"));
    dl_.init(static_cast<VkInstance>(instance.impl().instance), instance.impl().getInstanceProcAddr,
             static_cast<VkDevice>(device_), VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr);
    queue_ = device_.getQueue(queueFamily_, 0, dl_);

    RTX_VK_ASSIGN(allocator_, createAllocator(instance.impl(), physicalDevice_, device_, dl_,
                                              VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT));
    RTX_VK_ASSIGN(commandPool_,
                  unwrap(device_.createCommandPool(
                             vk::CommandPoolCreateInfo{
                                 vk::CommandPoolCreateFlagBits::eResetCommandBuffer, queueFamily_},
                             nullptr, dl_),
                         "vkCreateCommandPool"));

    // Ray tracing properties, only for the structures whose extensions the device offers.
    vk::PhysicalDeviceProperties2 props2;
    void** tail = &props2.pNext;
    if (hasAll(info.capabilities, DeviceCapabilities::AccelerationStructure)) {
        *tail = &asProps_;
        tail = &asProps_.pNext;
    }
    if (hasAll(info.capabilities, DeviceCapabilities::RayTracingPipeline)) {
        *tail = &rtProps_;
        tail = &rtProps_.pNext;
    }
    physicalDevice_.getProperties2(&props2);
    asProps_.pNext = nullptr;
    rtProps_.pNext = nullptr;
    return {};
}

void VulkanDevice::destroy() {
    if (!device_) {
        return;
    }
    (void)device_.waitIdle(dl_);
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
    queue_ = vk::Queue{};
    physicalDevice_ = vk::PhysicalDevice{};
}

}  // namespace rtx::render::vulkan_common
