#include "render/vulkan_common/vk_internal.hpp"

#include <algorithm>
#include <string_view>

namespace rtx::render::vulkan_common {

namespace {

[[nodiscard]] DeviceType mapType(vk::PhysicalDeviceType type) noexcept {
    switch (type) {
    case vk::PhysicalDeviceType::eDiscreteGpu:
        return DeviceType::Discrete;
    case vk::PhysicalDeviceType::eIntegratedGpu:
        return DeviceType::Integrated;
    case vk::PhysicalDeviceType::eVirtualGpu:
        return DeviceType::Virtual;
    case vk::PhysicalDeviceType::eCpu:
        return DeviceType::Cpu;
    case vk::PhysicalDeviceType::eOther:
        break;
    }
    return DeviceType::Other;
}

}  // namespace

DeviceInfo queryDevice(vk::PhysicalDevice physicalDevice, std::uint32_t id) {
    DeviceInfo info;
    info.id = id;

    const vk::PhysicalDeviceProperties props = physicalDevice.getProperties();
    info.name = std::string{props.deviceName.data()};
    info.vendorId = props.vendorID;
    info.type = mapType(props.deviceType);
    info.apiVersion = props.apiVersion;

    // Identity: driver UUID (core 1.1) and, when exposed, the LUID and the PCI address.
    {
        vk::PhysicalDeviceIDProperties idProps;
        vk::PhysicalDevicePCIBusInfoPropertiesEXT pciProps;
        vk::PhysicalDeviceProperties2 props2;
        props2.pNext = &idProps;
        auto extResultForPci = physicalDevice.enumerateDeviceExtensionProperties();
        const bool hasPciInfo =
            extResultForPci.result == vk::Result::eSuccess &&
            std::ranges::any_of(extResultForPci.value, [](const vk::ExtensionProperties& e) {
                return std::string_view{e.extensionName.data()} ==
                       VK_EXT_PCI_BUS_INFO_EXTENSION_NAME;
            });
        if (hasPciInfo) {
            idProps.pNext = &pciProps;
        }
        if (props.apiVersion >= VK_API_VERSION_1_1) {
            physicalDevice.getProperties2(&props2);
            std::ranges::copy(idProps.deviceUUID, info.identity.uuid.begin());
            if (idProps.deviceLUIDValid == VK_TRUE) {
                std::ranges::copy(idProps.deviceLUID, info.identity.luid.emplace().begin());
            }
            if (hasPciInfo) {
                info.identity.pci = PciAddress{.domain = pciProps.pciDomain,
                                               .bus = pciProps.pciBus,
                                               .device = pciProps.pciDevice,
                                               .function = pciProps.pciFunction};
            }
        }
    }

    // Extensions.
    auto extResult = physicalDevice.enumerateDeviceExtensionProperties();
    std::vector<vk::ExtensionProperties> extensions;
    if (extResult.result == vk::Result::eSuccess) {
        extensions = std::move(extResult.value);
    }
    const auto hasExtension = [&](std::string_view name) {
        return std::ranges::any_of(extensions, [&](const vk::ExtensionProperties& e) {
            return std::string_view{e.extensionName.data()} == name;
        });
    };
    const bool hasAccel = hasExtension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
    const bool hasRtPipeline = hasExtension(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
    const bool hasRayQuery = hasExtension(VK_KHR_RAY_QUERY_EXTENSION_NAME);
    const bool hasDeferred = hasExtension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);

    if (hasDeferred) {
        info.capabilities |= DeviceCapabilities::DeferredHostOperations;
    }

    // Features. Chain only the structures whose extensions (or core versions) are available.
    if (props.apiVersion >= VK_API_VERSION_1_1) {
        vk::PhysicalDeviceFeatures2 features2;
        vk::PhysicalDeviceVulkan12Features vk12;
        vk::PhysicalDeviceVulkan13Features vk13;
        vk::PhysicalDeviceAccelerationStructureFeaturesKHR accel;
        vk::PhysicalDeviceRayTracingPipelineFeaturesKHR rtPipeline;
        vk::PhysicalDeviceRayQueryFeaturesKHR rayQuery;

        void** tail = &features2.pNext;
        const auto chain = [&](auto& s) {
            *tail = &s;
            tail = &s.pNext;
        };
        if (props.apiVersion >= VK_API_VERSION_1_2) {
            chain(vk12);
        }
        if (props.apiVersion >= VK_API_VERSION_1_3) {
            chain(vk13);
        }
        if (hasAccel) {
            chain(accel);
        }
        if (hasRtPipeline) {
            chain(rtPipeline);
        }
        if (hasRayQuery) {
            chain(rayQuery);
        }
        physicalDevice.getFeatures2(&features2);

        if (features2.features.shaderInt64 == VK_TRUE) {
            info.capabilities |= DeviceCapabilities::ShaderInt64;
        }
        if (props.apiVersion >= VK_API_VERSION_1_2 && vk12.bufferDeviceAddress == VK_TRUE) {
            info.capabilities |= DeviceCapabilities::BufferDeviceAddress;
        }
        if (props.apiVersion >= VK_API_VERSION_1_3) {
            if (vk13.synchronization2 == VK_TRUE) {
                info.capabilities |= DeviceCapabilities::Synchronization2;
            }
            if (vk13.dynamicRendering == VK_TRUE) {
                info.capabilities |= DeviceCapabilities::DynamicRendering;
            }
        }
        if (hasAccel && accel.accelerationStructure == VK_TRUE) {
            info.capabilities |= DeviceCapabilities::AccelerationStructure;
        }
        if (hasRtPipeline && rtPipeline.rayTracingPipeline == VK_TRUE) {
            info.capabilities |= DeviceCapabilities::RayTracingPipeline;
        }
        if (hasRayQuery && rayQuery.rayQuery == VK_TRUE) {
            info.capabilities |= DeviceCapabilities::RayQuery;
        }
    }

    // Timestamps: a graphics+compute queue family with timestampValidBits > 0.
    const auto families = physicalDevice.getQueueFamilyProperties();
    const bool timestamps = std::ranges::any_of(families, [](const vk::QueueFamilyProperties& f) {
        const auto needed = vk::QueueFlagBits::eGraphics | vk::QueueFlagBits::eCompute;
        return (f.queueFlags & needed) == needed && f.timestampValidBits > 0;
    });
    if (timestamps) {
        info.capabilities |= DeviceCapabilities::Timestamps;
    }

    return info;
}

std::vector<DeviceInfo> queryDevices(const VulkanInstance::Impl& impl) {
    std::vector<DeviceInfo> result;
    result.reserve(impl.physicalDevices.size());
    for (std::uint32_t i = 0; i < impl.physicalDevices.size(); ++i) {
        result.push_back(queryDevice(impl.physicalDevices[i], i));
    }
    return result;
}

}  // namespace rtx::render::vulkan_common
