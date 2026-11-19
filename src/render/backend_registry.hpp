#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Pure CPU registry of the known rendering backends: names, ids, device requirements, support
// evaluation and the startup policy over per-backend device lists. No GPU API types
// (constitution, Principles II and VI). See
// specs/004-hiprt-backend/contracts/registry-and-app.md.

namespace rtx::render {

enum class BackendId : std::uint8_t {
    VulkanRtPipeline,
    VulkanRayQuery,
#ifdef RTX_HAVE_HIPRT
    Hiprt,
#endif
};

#ifdef RTX_HAVE_HIPRT
inline constexpr std::size_t kBackendCount = 3;
#else
inline constexpr std::size_t kBackendCount = 2;
#endif

struct BackendDescriptor {
    BackendId id;
    std::string_view name;   // display name
    std::string_view cliId;  // --backend value
    BackendRequirements requirements;
    // Overlay text while the backend prepares itself for the first time on a machine (kernel
    // compilation); empty when creation is always quick.
    std::string_view preparationText;
};

// Fixed order: VulkanRtPipeline, VulkanRayQuery, Hiprt (when built in). The single source of
// truth for requirements.
[[nodiscard]] std::span<const BackendDescriptor> knownBackends() noexcept;
[[nodiscard]] const BackendDescriptor& backendDescriptor(BackendId id) noexcept;

// The devices one backend's API reports, in its enumeration order (DeviceInfo::id = index the
// backend's factory accepts). `unavailableReason` is non-empty when the list could not be
// obtained at all (e.g. "HIP runtime not found"); then `devices` is empty.
struct BackendDeviceList {
    BackendId id;
    std::vector<DeviceInfo> devices;
    std::string unavailableReason;
};

struct BackendAvailability {
    BackendDescriptor backend{};
    bool supported{false};
    std::string reason;  // empty when supported
};

// One entry per known backend, in list order: supported when its list has a selectable device;
// otherwise the unavailable reason, the joined per-device reasons, or "No devices".
[[nodiscard]] std::vector<BackendAvailability>
evaluateBackends(std::span<const BackendDeviceList> lists);

struct StartupChoice {
    BackendId backend{BackendId::VulkanRtPipeline};
    DeviceInfo device;
};

// The preferred backend if its list has a selectable device; otherwise the first backend in
// list order with one; the device is pickDefaultDevice() of that list. Otherwise
// Error{NoCapableDevice} listing, per backend, every device with its reason.
[[nodiscard]] std::expected<StartupChoice, core::Error>
chooseStartupBackend(std::span<const BackendDeviceList> lists, std::optional<BackendId> preferred);

// Case-insensitive match of cliId; nullopt for unknown names.
[[nodiscard]] std::optional<BackendId> parseBackendId(std::string_view text) noexcept;

}  // namespace rtx::render
