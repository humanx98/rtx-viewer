#pragma once

// Internal header (Vulkan types): optional device extensions of the GPU frame path.

#include "render/renderer.hpp"
#include "render/vulkan_common/external_handles.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::render::vulkan_common {

struct InteropExtensions {
    bool externalMemory{false};     // kExternalMemoryExtension
    bool externalSemaphore{false};  // kExternalSemaphoreExtension
    bool dmaBuf{false};             // VK_EXT_external_memory_dma_buf (Linux)

    [[nodiscard]] bool exportMemory() const noexcept { return externalMemory; }
    [[nodiscard]] bool exportSemaphores() const noexcept { return externalSemaphore; }
    [[nodiscard]] std::string missing() const {
        std::string text;
        if (!externalMemory) {
            text += kExternalMemoryExtension;
        }
        if (!externalSemaphore) {
            text += (text.empty() ? "" : ", ") + std::string{kExternalSemaphoreExtension};
        }
        return text.empty() ? text : "missing " + text;
    }
};

// Which of the three the physical device offers; appends their names to `extensions`.
[[nodiscard]] inline InteropExtensions
queryInteropExtensions(vk::PhysicalDevice physicalDevice, std::vector<const char*>& extensions) {
    InteropExtensions result;
    const auto available = physicalDevice.enumerateDeviceExtensionProperties();
    if (available.result != vk::Result::eSuccess) {
        return result;
    }
    const auto has = [&](const char* name) {
        return std::ranges::any_of(available.value, [&](const vk::ExtensionProperties& e) {
            return std::string_view{e.extensionName.data()} == name;
        });
    };
    if (has(kExternalMemoryExtension)) {
        result.externalMemory = true;
        extensions.push_back(kExternalMemoryExtension);
        if (has(VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME)) {
            result.dmaBuf = true;
            extensions.push_back(VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME);
        }
    }
    if (has(kExternalSemaphoreExtension)) {
        result.externalSemaphore = true;
        extensions.push_back(kExternalSemaphoreExtension);
    }
    return result;
}

}  // namespace rtx::render::vulkan_common
