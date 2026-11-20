#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/vulkan_common/interop_extensions.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <cstdint>
#include <expected>
#include <limits>
#include <vector>

namespace rtx::render::vulkan_common {

// What a renderer needs from its logical device beyond the common baseline (shaderInt64,
// bufferDeviceAddress, synchronization2, one graphics+compute queue with timestamps).
struct DeviceSpec {
    std::vector<const char*> extensions;
    // Head of the backend's feature-structure chain (e.g. acceleration structure + ray query
    // features), appended after the baseline structures. Must stay alive during create().
    void* featureChain{nullptr};
};

// Move-only owner of one logical device and its queue, allocator and command pool, plus the
// timestamp and ray tracing properties a renderer needs. Destruction order: command pool ->
// allocator -> device.
class VulkanDevice {
public:
    VulkanDevice() = default;
    VulkanDevice(const VulkanDevice&) = delete;
    VulkanDevice& operator=(const VulkanDevice&) = delete;
    VulkanDevice(VulkanDevice&&) = delete;
    VulkanDevice& operator=(VulkanDevice&&) = delete;
    ~VulkanDevice();

    [[nodiscard]] std::expected<void, core::Error>
    create(const VulkanInstance& instance, const DeviceInfo& info, const DeviceSpec& spec);
    void destroy();

    [[nodiscard]] vk::PhysicalDevice physicalDevice() const noexcept { return physicalDevice_; }
    [[nodiscard]] vk::Device device() const noexcept { return device_; }
    [[nodiscard]] const Dispatch& dispatch() const noexcept { return dl_; }
    [[nodiscard]] std::uint32_t queueFamily() const noexcept { return queueFamily_; }
    [[nodiscard]] vk::Queue queue() const noexcept { return queue_; }
    [[nodiscard]] VmaAllocator allocator() const noexcept { return allocator_; }
    [[nodiscard]] vk::CommandPool commandPool() const noexcept { return commandPool_; }
    [[nodiscard]] float timestampPeriodNs() const noexcept { return timestampPeriodNs_; }
    [[nodiscard]] std::uint64_t timestampMask() const noexcept { return timestampMask_; }
    [[nodiscard]] const vk::PhysicalDeviceAccelerationStructurePropertiesKHR&
    accelerationStructureProperties() const noexcept {
        return asProps_;
    }
    [[nodiscard]] const vk::PhysicalDeviceRayTracingPipelinePropertiesKHR&
    rayTracingPipelineProperties() const noexcept {
        return rtProps_;
    }
    [[nodiscard]] const InteropExtensions& interop() const noexcept { return interop_; }
    [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(device_); }

private:
    vk::PhysicalDevice physicalDevice_;
    Dispatch dl_;
    vk::Device device_;
    std::uint32_t queueFamily_{0};
    vk::Queue queue_;
    VmaAllocator allocator_{nullptr};
    vk::CommandPool commandPool_;
    float timestampPeriodNs_{1.0F};
    std::uint64_t timestampMask_{std::numeric_limits<std::uint64_t>::max()};
    vk::PhysicalDeviceAccelerationStructurePropertiesKHR asProps_;
    vk::PhysicalDeviceRayTracingPipelinePropertiesKHR rtProps_;
    InteropExtensions interop_;
};

}  // namespace rtx::render::vulkan_common
