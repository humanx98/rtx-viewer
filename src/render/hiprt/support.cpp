#include "render/hiprt/support.hpp"

namespace rtx::render::hiprt {

DeviceInfo describeHipDevice(std::uint32_t ordinal, const HipDeviceDescription& d) {
    constexpr std::uint32_t kAmdVendorId = 0x1002;
    constexpr std::uint32_t kMajorDivisor = 10'000'000;
    constexpr std::uint32_t kMinorDivisor = 100'000;
    const std::uint32_t major = d.runtimeVersion / kMajorDivisor;
    const std::uint32_t minor = (d.runtimeVersion / kMinorDivisor) % 100;
    return DeviceInfo{
        .id = ordinal,
        .name = d.name,
        .vendorId = kAmdVendorId,
        .type = d.integrated ? DeviceType::Integrated : DeviceType::Discrete,
        .apiVersion = makeApiVersion(major, minor),
        .capabilities = DeviceCapabilities::Hip,
        .identity = {.pci = PciAddress{.domain = d.pciDomain,
                                       .bus = d.pciBus,
                                       .device = d.pciDevice,
                                       .function = 0},
                     .uuid = {}},
    };
}

std::array<float, 12> frameMatrix(const glm::mat4& placement) noexcept {
    std::array<float, 12> m{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            m[static_cast<std::size_t>(r * 4 + c)] = placement[c][r];
        }
    }
    return m;
}

}  // namespace rtx::render::hiprt
