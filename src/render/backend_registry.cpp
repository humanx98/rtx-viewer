#include "render/backend_registry.hpp"

#include "render/device_selection.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace rtx::render {

namespace {

constexpr DeviceCapabilities kVulkanCommon =
    DeviceCapabilities::AccelerationStructure | DeviceCapabilities::BufferDeviceAddress |
    DeviceCapabilities::DeferredHostOperations | DeviceCapabilities::Synchronization2 |
    DeviceCapabilities::ShaderInt64 | DeviceCapabilities::Timestamps;

constexpr std::array<BackendDescriptor, 2> kBackends = {
    BackendDescriptor{
        .id = BackendId::VulkanRtPipeline,
        .name = "Vulkan RT pipeline",
        .cliId = "vulkan-rt",
        .requirements = {.minApiVersion = makeApiVersion(1, 3),
                         .required = kVulkanCommon | DeviceCapabilities::RayTracingPipeline},
    },
    BackendDescriptor{
        .id = BackendId::VulkanRayQuery,
        .name = "Vulkan ray query",
        .cliId = "vulkan-rq",
        .requirements = {.minApiVersion = makeApiVersion(1, 3),
                         .required = kVulkanCommon | DeviceCapabilities::RayQuery},
    },
};

[[nodiscard]] bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    return std::ranges::equal(
        a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

}  // namespace

std::span<const BackendDescriptor> knownBackends() noexcept {
    return kBackends;
}

const BackendDescriptor& backendDescriptor(BackendId id) noexcept {
    for (const BackendDescriptor& b : kBackends) {
        if (b.id == id) {
            return b;
        }
    }
    return kBackends.front();
}

std::vector<BackendAvailability> evaluateBackends(const DeviceInfo& device) {
    std::vector<BackendAvailability> result;
    result.reserve(kBackends.size());
    for (const BackendDescriptor& backend : kBackends) {
        const auto candidates = evaluateDevices(std::span{&device, 1}, backend.requirements);
        result.push_back(BackendAvailability{.backend = backend,
                                             .supported = candidates.front().selectable,
                                             .reason = candidates.front().reason});
    }
    return result;
}

std::expected<StartupChoice, core::Error> chooseStartupBackend(std::span<const DeviceInfo> devices,
                                                               std::optional<BackendId> preferred) {
    const auto tryBackend = [&](const BackendDescriptor& backend) -> std::optional<DeviceInfo> {
        const auto candidates = evaluateDevices(devices, backend.requirements);
        if (auto picked = pickDefaultDevice(candidates); picked) {
            return *picked;
        }
        return std::nullopt;
    };

    if (preferred) {
        if (auto dev = tryBackend(backendDescriptor(*preferred)); dev) {
            return StartupChoice{.backend = *preferred, .device = std::move(*dev)};
        }
    }
    for (const BackendDescriptor& backend : kBackends) {
        if (auto dev = tryBackend(backend); dev) {
            return StartupChoice{.backend = backend.id, .device = std::move(*dev)};
        }
    }

    std::string message;
    for (const BackendDescriptor& backend : kBackends) {
        const auto candidates = evaluateDevices(devices, backend.requirements);
        std::string reasons;
        for (const DeviceCandidate& c : candidates) {
            if (!reasons.empty()) {
                reasons += "; ";
            }
            reasons += std::format("{}: {}", c.info.name, c.reason);
        }
        if (reasons.empty()) {
            reasons = "no Vulkan devices found";
        }
        if (!message.empty()) {
            message += " | ";
        }
        message += std::format("{}: {}", backend.name, reasons);
    }
    return core::makeError(core::ErrorCode::NoCapableDevice, std::move(message));
}

std::optional<BackendId> parseBackendId(std::string_view text) noexcept {
    for (const BackendDescriptor& b : kBackends) {
        if (equalsIgnoreCase(text, b.cliId)) {
            return b.id;
        }
    }
    return std::nullopt;
}

}  // namespace rtx::render
