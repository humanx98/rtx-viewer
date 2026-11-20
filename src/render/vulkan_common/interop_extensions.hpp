#pragma once

// Internal header (Vulkan types): optional device extensions of the GPU frame path.

#include "render/renderer.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace rtx::render::vulkan_common {

struct InteropExtensions {
    bool externalMemoryFd{false};     // VK_KHR_external_memory_fd
    bool externalSemaphoreFd{false};  // VK_KHR_external_semaphore_fd
    bool dmaBuf{false};               // VK_EXT_external_memory_dma_buf

    [[nodiscard]] bool exportMemory() const noexcept { return externalMemoryFd; }
    [[nodiscard]] bool exportSemaphores() const noexcept { return externalSemaphoreFd; }
    [[nodiscard]] std::string missing() const {
        std::string text;
        if (!externalMemoryFd) {
            text += "VK_KHR_external_memory_fd";
        }
        if (!externalSemaphoreFd) {
            text += (text.empty() ? "" : ", ") + std::string{"VK_KHR_external_semaphore_fd"};
        }
        return text.empty() ? text : "missing " + text;
    }
};

// Which of the three the physical device offers; appends their names to `extensions`.
[[nodiscard]] inline InteropExtensions queryInteropExtensions(vk::PhysicalDevice physicalDevice,
                                                              std::vector<const char*>& extensions) {
    InteropExtensions result;
    const auto available = physicalDevice.enumerateDeviceExtensionProperties();
    if (available.result != vk::Result::eSuccess) {
        return result;
    }
    const auto has = [&](const char* name) {
        for (const vk::ExtensionProperties& e : available.value) {
            if (std::string_view{e.extensionName.data()} == name) {
                return true;
            }
        }
        return false;
    };
    if (has(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME)) {
        result.externalMemoryFd = true;
        extensions.push_back(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME);
        if (has(VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME)) {
            result.dmaBuf = true;
            extensions.push_back(VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME);
        }
    }
    if (has(VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME)) {
        result.externalSemaphoreFd = true;
        extensions.push_back(VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME);
    }
    return result;
}

[[nodiscard]] inline vk::ExternalMemoryHandleTypeFlagBits toVulkan(HandleKind kind) noexcept {
    return kind == HandleKind::DmaBuf ? vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT
                                      : vk::ExternalMemoryHandleTypeFlagBits::eOpaqueFd;
}

}  // namespace rtx::render::vulkan_common
