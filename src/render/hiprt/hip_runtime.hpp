#pragma once

// Internal header of the HIPRT backend (HIP types; never included from outside the directory).

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/hiprt/hiprt_internal.hpp"
#include "render/hiprt/support.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace rtx::render::hiprt {

// Process-wide HIP runtime: loads libamdhip64 / libhiprtc from the directory fixed at build
// time (RTX_HIP_LIB_DIR, research R3) once, and enumerates the devices once.
class HipRuntime {
public:
    static HipRuntime& instance();

    // Error{NoCapableDevice, "HIP runtime not found"} when the libraries cannot be loaded or
    // initialised; "No HIP devices" for an empty list.
    [[nodiscard]] std::expected<std::span<const DeviceInfo>, core::Error> devices();

    [[nodiscard]] oroDevice rawDevice(std::uint32_t ordinal) const;
    [[nodiscard]] const std::string& gcnArchName(std::uint32_t ordinal) const;

private:
    HipRuntime() = default;
    void initialize();

    bool initialized_{false};
    std::optional<core::Error> error_;
    std::vector<DeviceInfo> devices_;
    std::vector<oroDevice> rawDevices_;
    std::vector<std::string> archNames_;
};

}  // namespace rtx::render::hiprt
