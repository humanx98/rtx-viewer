#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"

#include <expected>
#include <memory>
#include <span>
#include <vector>

namespace rtx::render::vulkan_common {

// The single VkInstance of the process (constitution, Principle III). Opaque: this header
// exposes no Vulkan types; Vulkan implementation directories reach the handle through
// vk_internal.hpp.
class VulkanInstance {
public:
    // `requiredExtensions`: instance extensions the window system needs (from GLFW). In debug
    // builds the Khronos validation layer and a debug messenger are enabled when available.
    [[nodiscard]] static std::expected<std::unique_ptr<VulkanInstance>, core::Error>
    create(std::span<const char* const> requiredExtensions);

    VulkanInstance(const VulkanInstance&) = delete;
    VulkanInstance& operator=(const VulkanInstance&) = delete;
    VulkanInstance(VulkanInstance&&) = delete;
    VulkanInstance& operator=(VulkanInstance&&) = delete;
    ~VulkanInstance();

    // Every physical device the Vulkan loader reports, as plain descriptions.
    [[nodiscard]] std::vector<DeviceInfo> devices() const;

    struct Impl;
    [[nodiscard]] const Impl& impl() const noexcept { return *impl_; }

private:
    explicit VulkanInstance(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace rtx::render::vulkan_common
