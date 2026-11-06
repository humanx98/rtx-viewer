#include "render/device_selection.hpp"

#include <array>
#include <format>
#include <string>

namespace rtx::render {

std::string_view capabilityName(DeviceCapabilities single) noexcept {
    switch (single) {
    case DeviceCapabilities::AccelerationStructure:
        return "VK_KHR_acceleration_structure";
    case DeviceCapabilities::RayTracingPipeline:
        return "VK_KHR_ray_tracing_pipeline";
    case DeviceCapabilities::RayQuery:
        return "VK_KHR_ray_query";
    case DeviceCapabilities::BufferDeviceAddress:
        return "bufferDeviceAddress feature";
    case DeviceCapabilities::DeferredHostOperations:
        return "VK_KHR_deferred_host_operations";
    case DeviceCapabilities::Synchronization2:
        return "synchronization2 feature";
    case DeviceCapabilities::ShaderInt64:
        return "shaderInt64 feature";
    case DeviceCapabilities::Timestamps:
        return "timestamp queries";
    case DeviceCapabilities::DynamicRendering:
        return "dynamicRendering feature";
    case DeviceCapabilities::None:
        break;
    }
    return "unknown capability";
}

namespace {

constexpr std::array kAllCapabilities = {
    DeviceCapabilities::AccelerationStructure, DeviceCapabilities::RayTracingPipeline,
    DeviceCapabilities::RayQuery,              DeviceCapabilities::BufferDeviceAddress,
    DeviceCapabilities::DeferredHostOperations, DeviceCapabilities::Synchronization2,
    DeviceCapabilities::ShaderInt64,           DeviceCapabilities::Timestamps,
    DeviceCapabilities::DynamicRendering,
};

[[nodiscard]] std::string typeReason(DeviceType type) {
    switch (type) {
    case DeviceType::Discrete:
        return {};
    case DeviceType::Integrated:
        return "Integrated GPU";
    case DeviceType::Cpu:
        return "CPU / software device";
    case DeviceType::Virtual:
        return "Virtual GPU";
    case DeviceType::Other:
        return "Unknown device type";
    }
    return "Unknown device type";
}

void appendReason(std::string& reason, std::string_view part) {
    if (!reason.empty()) {
        reason += "; ";
    }
    reason += part;
}

}  // namespace

std::vector<DeviceCandidate> evaluateDevices(std::span<const DeviceInfo> devices,
                                             const BackendRequirements& requirements) {
    std::vector<DeviceCandidate> result;
    result.reserve(devices.size());

    for (const DeviceInfo& info : devices) {
        DeviceCandidate candidate{.info = info, .selectable = false, .reason = {}};

        if (std::string r = typeReason(info.type); !r.empty()) {
            appendReason(candidate.reason, r);
        }

        if (info.apiVersion < requirements.minApiVersion) {
            appendReason(candidate.reason,
                         std::format("Vulkan API version {}.{} below required {}.{}",
                                     apiVersionMajor(info.apiVersion),
                                     apiVersionMinor(info.apiVersion),
                                     apiVersionMajor(requirements.minApiVersion),
                                     apiVersionMinor(requirements.minApiVersion)));
        }

        for (const DeviceCapabilities cap : kAllCapabilities) {
            if (hasAll(requirements.required, cap) && !hasAll(info.capabilities, cap)) {
                appendReason(candidate.reason, std::format("Missing {}", capabilityName(cap)));
            }
        }

        candidate.selectable = candidate.reason.empty();
        result.push_back(std::move(candidate));
    }

    return result;
}

std::expected<DeviceInfo, core::Error>
pickDefaultDevice(std::span<const DeviceCandidate> candidates) {
    for (const DeviceCandidate& c : candidates) {
        if (c.selectable) {
            return c.info;
        }
    }

    if (candidates.empty()) {
        return core::makeError(core::ErrorCode::NoCapableDevice, "No Vulkan devices found");
    }

    std::string message;
    for (const DeviceCandidate& c : candidates) {
        if (!message.empty()) {
            message += "; ";
        }
        message += std::format("{}: {}", c.info.name, c.reason);
    }
    return core::makeError(core::ErrorCode::NoCapableDevice, std::move(message));
}

}  // namespace rtx::render
