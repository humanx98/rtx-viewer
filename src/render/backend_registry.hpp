#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Pure CPU registry of the known rendering backends: names, ids, device requirements, support
// evaluation and the startup policy. No GPU API types (constitution, Principles II and VI).
// See specs/002-vulkan-ray-query-backend/contracts/backend-registry.md.

namespace rtx::render {

enum class BackendId : std::uint8_t { VulkanRtPipeline, VulkanRayQuery };

struct BackendDescriptor {
    BackendId id;
    std::string_view name;   // display name
    std::string_view cliId;  // --backend value
    BackendRequirements requirements;
};

// Fixed order: VulkanRtPipeline, VulkanRayQuery. The single source of truth for requirements.
[[nodiscard]] std::span<const BackendDescriptor> knownBackends() noexcept;
[[nodiscard]] const BackendDescriptor& backendDescriptor(BackendId id) noexcept;

struct BackendAvailability {
    BackendDescriptor backend{};
    bool supported{false};
    std::string reason;  // empty when supported
};

// One entry per known backend, in list order, evaluated against a single device.
[[nodiscard]] std::vector<BackendAvailability> evaluateBackends(const DeviceInfo& device);

struct StartupChoice {
    BackendId backend{BackendId::VulkanRtPipeline};
    DeviceInfo device;
};

// The preferred backend if some device is selectable for it; otherwise the first backend in
// list order with a selectable device; otherwise Error{NoCapableDevice} listing, per backend,
// every device with its reason.
[[nodiscard]] std::expected<StartupChoice, core::Error>
chooseStartupBackend(std::span<const DeviceInfo> devices, std::optional<BackendId> preferred);

// Case-insensitive match of cliId; nullopt for unknown names.
[[nodiscard]] std::optional<BackendId> parseBackendId(std::string_view text) noexcept;

}  // namespace rtx::render
