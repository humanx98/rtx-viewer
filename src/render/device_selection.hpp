#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"

#include <expected>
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

}  // namespace rtx::render
