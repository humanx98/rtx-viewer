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

constexpr std::array<BackendDescriptor, kBackendCount> kBackends = {
    BackendDescriptor{
        .id = BackendId::VulkanRtPipeline,
        .name = "Vulkan RT pipeline",
        .cliId = "vulkan-rt",
        .requirements = {.minApiVersion = makeApiVersion(1, 3),
                         .required = kVulkanCommon | DeviceCapabilities::RayTracingPipeline,
                         .requireDiscrete = true},
        .preparationText = "",
    },
    BackendDescriptor{
        .id = BackendId::VulkanRayQuery,
        .name = "Vulkan ray query",
        .cliId = "vulkan-rq",
        .requirements = {.minApiVersion = makeApiVersion(1, 3),
                         .required = kVulkanCommon | DeviceCapabilities::RayQuery,
                         .requireDiscrete = true},
        .preparationText = "",
    },
#ifdef RTX_HAVE_HIPRT
    BackendDescriptor{
        .id = BackendId::Hiprt,
        .name = "HIPRT",
        .cliId = "hiprt",
        .requirements = {.minApiVersion = 0,
                         .required = DeviceCapabilities::Hip,
                         .requireDiscrete = true},
        .preparationText = "Compiling HIPRT kernels…",
    },
#endif
};

[[nodiscard]] bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    return std::ranges::equal(
        a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

[[nodiscard]] const BackendDeviceList* findList(std::span<const BackendDeviceList> lists,
                                                BackendId id) noexcept {
    for (const BackendDeviceList& l : lists) {
        if (l.id == id) {
            return &l;
        }
    }
    return nullptr;
}

// "<device>: <reason>; ..." for every device, or the fallback text.
[[nodiscard]] std::string joinedReasons(std::span<const DeviceCandidate> candidates,
                                        std::string_view fallback) {
    std::string reasons;
    for (const DeviceCandidate& c : candidates) {
        if (!reasons.empty()) {
            reasons += "; ";
        }
        reasons += std::format("{}: {}", c.info.name, c.reason);
    }
    return reasons.empty() ? std::string{fallback} : reasons;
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

std::vector<BackendAvailability> evaluateBackends(std::span<const BackendDeviceList> lists) {
    std::vector<BackendAvailability> result;
    result.reserve(kBackends.size());
    for (const BackendDescriptor& backend : kBackends) {
        BackendAvailability entry{.backend = backend, .supported = false, .reason = {}};
        const BackendDeviceList* list = findList(lists, backend.id);
        if (list == nullptr) {
            entry.reason = "No devices";
        } else if (!list->unavailableReason.empty()) {
            entry.reason = list->unavailableReason;
        } else {
            const auto candidates = evaluateDevices(list->devices, backend.requirements);
            entry.supported = std::ranges::any_of(
                candidates, [](const DeviceCandidate& c) { return c.selectable; });
            if (!entry.supported) {
                entry.reason = joinedReasons(candidates, "No devices");
            }
        }
        result.push_back(std::move(entry));
    }
    return result;
}

std::expected<StartupChoice, core::Error>
chooseStartupBackend(std::span<const BackendDeviceList> lists, std::optional<BackendId> preferred) {
    const auto tryBackend = [&](const BackendDescriptor& backend) -> std::optional<DeviceInfo> {
        const BackendDeviceList* list = findList(lists, backend.id);
        if (list == nullptr || !list->unavailableReason.empty()) {
            return std::nullopt;
        }
        const auto candidates = evaluateDevices(list->devices, backend.requirements);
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
        const BackendDeviceList* list = findList(lists, backend.id);
        std::string reasons;
        if (list == nullptr) {
            reasons = "no devices found";
        } else if (!list->unavailableReason.empty()) {
            reasons = list->unavailableReason;
        } else {
            reasons = joinedReasons(evaluateDevices(list->devices, backend.requirements),
                                    "no devices found");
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
