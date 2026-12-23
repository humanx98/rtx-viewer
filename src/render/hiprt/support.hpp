#pragma once

#include "render/device_info.hpp"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// Pure CPU helpers of the HIPRT backend (no HIP types): unit tested without ROCm and compiled
// into the always-built library rtx_hiprt_support. See specs/004-hiprt-backend/data-model.md.

namespace rtx::render::hiprt {

// What HIP reports about a device, as plain data.
struct HipDeviceDescription {
    std::string name;
    bool integrated{false};
    std::uint32_t pciDomain{0};
    std::uint32_t pciBus{0};
    std::uint32_t pciDevice{0};
    std::optional<std::array<std::uint8_t, 8>> luid;  // Windows only
    std::uint32_t runtimeVersion{0};                  // raw HIP value, e.g. 71600000 for 7.16
};

// DeviceInfo for the HIP device `ordinal`: vendor AMD, Integrated/Discrete from the flag,
// apiVersion = packed HIP runtime major/minor, capabilities = Hip, identity.pci from the PCI
// triple (function 0), identity.luid as reported, uuid unknown.
[[nodiscard]] DeviceInfo describeHipDevice(std::uint32_t ordinal, const HipDeviceDescription& d);

// Row-major 3x4 instance frame of HIPRT (`hiprtFrameMatrix::matrix`) from a glm placement:
// m[r * 4 + c] = placement[c][r].
[[nodiscard]] std::array<float, 12> frameMatrix(const glm::mat4& placement) noexcept;

}  // namespace rtx::render::hiprt
