#include "render/device_selection.hpp"

#include <algorithm>
#include <array>
#include <cctype>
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
    case DeviceCapabilities::Hip:
        return "HIP device";
    case DeviceCapabilities::None:
        break;
    }
    return "unknown capability";
}

namespace {

constexpr std::array kAllCapabilities = {
    DeviceCapabilities::AccelerationStructure,
    DeviceCapabilities::RayTracingPipeline,
    DeviceCapabilities::RayQuery,
    DeviceCapabilities::BufferDeviceAddress,
    DeviceCapabilities::DeferredHostOperations,
    DeviceCapabilities::Synchronization2,
    DeviceCapabilities::ShaderInt64,
    DeviceCapabilities::Timestamps,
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

        if (requirements.requireDiscrete) {
            if (std::string r = typeReason(info.type); !r.empty()) {
                appendReason(candidate.reason, r);
            }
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

bool sameIdentity(const DeviceIdentity& a, std::string_view nameA, const DeviceIdentity& b,
                  std::string_view nameB) noexcept {
    if (a.luid && b.luid) {
        return *a.luid == *b.luid;
    }
    if (a.pci && b.pci) {
        return *a.pci == *b.pci;
    }
    const bool aHasUuid = std::ranges::any_of(a.uuid, [](std::uint8_t v) { return v != 0; });
    const bool bHasUuid = std::ranges::any_of(b.uuid, [](std::uint8_t v) { return v != 0; });
    if (aHasUuid && bHasUuid) {
        return a.uuid == b.uuid;
    }
    return nameA == nameB;
}

bool sameDevice(const DeviceInfo& a, const DeviceInfo& b) noexcept {
    return sameIdentity(a.identity, a.name, b.identity, b.name);
}

std::expected<std::uint32_t, MatchError> matchDevice(std::span<const DeviceInfo> devices,
                                                     std::string_view needle) {
    const auto lower = [](std::string_view text) {
        std::string out(text.size(), '\0');
        std::ranges::transform(text, out.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    };
    const std::string want = lower(needle);
    std::optional<std::uint32_t> found;
    for (const DeviceInfo& d : devices) {
        if (!want.empty() && lower(d.name).contains(want)) {
            if (found) {
                return std::unexpected(MatchError::Ambiguous);
            }
            found = d.id;
        }
    }
    if (!found) {
        return std::unexpected(MatchError::None);
    }
    return *found;
}

std::optional<std::uint32_t> defaultDeviceFor(std::span<const DeviceCandidate> candidates,
                                              const DeviceInfo* current) {
    if (current != nullptr) {
        for (const DeviceCandidate& c : candidates) {
            if (c.selectable && sameDevice(c.info, *current)) {
                return c.info.id;
            }
        }
    }
    for (const DeviceCandidate& c : candidates) {
        if (c.selectable) {
            return c.info.id;
        }
    }
    return std::nullopt;
}

}  // namespace rtx::render
