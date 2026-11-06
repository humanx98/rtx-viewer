#include "render/vulkan_common/vulkan_instance.hpp"

#include "core/log.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

// Storage for the default dispatcher (instance-level calls). Device-level calls go through
// per-device dispatchers (see vk_internal.hpp).
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace rtx::render::vulkan_common {

namespace {

constexpr std::uint32_t kApiVersion = VK_API_VERSION_1_3;
constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

[[nodiscard]] bool validationRequested() {
    if (const char* env = std::getenv("RTX_VIEWER_VALIDATION"); env != nullptr) {
        return std::string_view{env} == "1";
    }
#ifdef RTX_DEBUG_BUILD
    return true;
#else
    return false;
#endif
}

VKAPI_ATTR vk::Bool32 VKAPI_CALL debugCallback(vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
                                               vk::DebugUtilsMessageTypeFlagsEXT /*types*/,
                                               const vk::DebugUtilsMessengerCallbackDataEXT* data,
                                               void* /*user*/) {
    const std::string_view message = data->pMessage != nullptr ? data->pMessage : "";
    if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eError) {
        core::logError("[vulkan] {}", message);
    } else if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning) {
        core::logWarn("[vulkan] {}", message);
    } else {
        core::logInfo("[vulkan] {}", message);
    }
    return VK_FALSE;
}

}  // namespace

VulkanInstance::VulkanInstance(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

VulkanInstance::~VulkanInstance() {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->messenger) {
        impl_->instance.destroyDebugUtilsMessengerEXT(impl_->messenger);
    }
    if (impl_->instance) {
        impl_->instance.destroy();
    }
}

std::expected<std::unique_ptr<VulkanInstance>, core::Error>
VulkanInstance::create(std::span<const char* const> requiredExtensions) {
    auto impl = std::make_unique<Impl>();
    impl->getInstanceProcAddr = vkGetInstanceProcAddr;
    impl->apiVersion = kApiVersion;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(impl->getInstanceProcAddr);

    // Available layers / extensions.
    RTX_VK_ASSIGN(const auto layerProps, unwrap(vk::enumerateInstanceLayerProperties(),
                                                "vkEnumerateInstanceLayerProperties"));
    RTX_VK_ASSIGN(const auto extProps, unwrap(vk::enumerateInstanceExtensionProperties(),
                                              "vkEnumerateInstanceExtensionProperties"));
    const auto hasLayer = [&](std::string_view name) {
        return std::ranges::any_of(layerProps, [&](const vk::LayerProperties& p) {
            return std::string_view{p.layerName.data()} == name;
        });
    };
    const auto hasExtension = [&](std::string_view name) {
        return std::ranges::any_of(extProps, [&](const vk::ExtensionProperties& p) {
            return std::string_view{p.extensionName.data()} == name;
        });
    };

    std::vector<const char*> extensions(requiredExtensions.begin(), requiredExtensions.end());
    for (const char* ext : extensions) {
        if (!hasExtension(ext)) {
            return core::makeError(core::ErrorCode::Vulkan,
                                   std::format("Required instance extension {} is missing", ext));
        }
    }

    std::vector<const char*> layers;
    const bool wantValidation = validationRequested();
    if (wantValidation && hasLayer(kValidationLayer)) {
        layers.push_back(kValidationLayer);
        impl->validationEnabled = true;
    } else if (wantValidation) {
        core::logWarn("Validation layer {} not available", kValidationLayer);
    }
    const bool debugUtils =
        impl->validationEnabled && hasExtension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (debugUtils) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    const vk::ApplicationInfo appInfo{"rtx-viewer", VK_MAKE_API_VERSION(0, 0, 1, 0), "rtx-viewer",
                                      VK_MAKE_API_VERSION(0, 0, 1, 0), kApiVersion};
    vk::DebugUtilsMessengerCreateInfoEXT messengerInfo{
        {},
        vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eError,
        vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
            vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
            vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance,
        debugCallback};

    vk::InstanceCreateInfo createInfo{{}, &appInfo, layers, extensions};
    if (debugUtils) {
        createInfo.pNext = &messengerInfo;
    }

    RTX_VK_ASSIGN(impl->instance, unwrap(vk::createInstance(createInfo), "vkCreateInstance"));
    VULKAN_HPP_DEFAULT_DISPATCHER.init(impl->instance);

    if (debugUtils) {
        auto messenger = impl->instance.createDebugUtilsMessengerEXT(messengerInfo);
        if (messenger.result == vk::Result::eSuccess) {
            impl->messenger = messenger.value;
        } else {
            core::logWarn("vkCreateDebugUtilsMessengerEXT: {}", vk::to_string(messenger.result));
        }
    }

    RTX_VK_ASSIGN(impl->physicalDevices,
                  unwrap(impl->instance.enumeratePhysicalDevices(), "vkEnumeratePhysicalDevices"));

    core::logInfo("Vulkan instance created (validation {}), {} physical device(s)",
                  impl->validationEnabled ? "on" : "off", impl->physicalDevices.size());
    return std::unique_ptr<VulkanInstance>(new VulkanInstance(std::move(impl)));
}

std::vector<DeviceInfo> VulkanInstance::devices() const {
    return queryDevices(*impl_);
}

}  // namespace rtx::render::vulkan_common
