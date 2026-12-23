#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rtx::render {

// Human-readable name of a single capability flag (used in "Missing ..." reasons).
[[nodiscard]] std::string_view capabilityName(DeviceCapabilities single) noexcept;

// Pure CPU device policy (constitution, Principle VI): integrated GPUs and CPU/software devices
// are listed but not selectable; discrete GPUs missing a required capability are not selectable
// with the missing capability named. Input order is preserved.
[[nodiscard]] std::vector<DeviceCandidate> evaluateDevices(std::span<const DeviceInfo> devices,
                                                           const BackendRequirements& requirements);

// First selectable candidate, or Error{NoCapableDevice} listing every device with its reason.
[[nodiscard]] std::expected<DeviceInfo, core::Error>
pickDefaultDevice(std::span<const DeviceCandidate> candidates);

// Same physical device: equal LUIDs when both are known, else equal PCI addresses when both are
// known, else equal non-zero UUIDs, else equal names.
[[nodiscard]] bool sameDevice(const DeviceInfo& a, const DeviceInfo& b) noexcept;
[[nodiscard]] bool sameIdentity(const DeviceIdentity& a, std::string_view nameA,
                                const DeviceIdentity& b, std::string_view nameB) noexcept;

enum class MatchError : std::uint8_t { None, Ambiguous };

// Case-insensitive substring of DeviceInfo::name; exactly one device must match.
[[nodiscard]] std::expected<std::uint32_t, MatchError>
matchDevice(std::span<const DeviceInfo> devices, std::string_view needle);

// The selectable candidate with the same identity as `current` (when given), else the first
// selectable candidate, else nullopt.
[[nodiscard]] std::optional<std::uint32_t>
defaultDeviceFor(std::span<const DeviceCandidate> candidates, const DeviceInfo* current);

}  // namespace rtx::render
