#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>

namespace rtx::render {

enum class DeviceType { Discrete, Integrated, Virtual, Cpu, Other };

// Capability flags a backend may require. Pure CPU description so that device filtering can be
// unit tested without a GPU (constitution, Principle VI).
enum class DeviceCapabilities : std::uint32_t {
    None = 0,
    AccelerationStructure = 1U << 0,
    RayTracingPipeline = 1U << 1,
    RayQuery = 1U << 2,
    BufferDeviceAddress = 1U << 3,
    DeferredHostOperations = 1U << 4,
    Synchronization2 = 1U << 5,
    ShaderInt64 = 1U << 6,
    Timestamps = 1U << 7,
    DynamicRendering = 1U << 8,
    Hip = 1U << 9,  // set on every device reported through HIP (HIPRT backend)
};

[[nodiscard]] constexpr DeviceCapabilities operator|(DeviceCapabilities a,
                                                     DeviceCapabilities b) noexcept {
    using U = std::underlying_type_t<DeviceCapabilities>;
    return static_cast<DeviceCapabilities>(static_cast<U>(a) | static_cast<U>(b));
}

[[nodiscard]] constexpr DeviceCapabilities operator&(DeviceCapabilities a,
                                                     DeviceCapabilities b) noexcept {
    using U = std::underlying_type_t<DeviceCapabilities>;
    return static_cast<DeviceCapabilities>(static_cast<U>(a) & static_cast<U>(b));
}

constexpr DeviceCapabilities& operator|=(DeviceCapabilities& a, DeviceCapabilities b) noexcept {
    a = a | b;
    return a;
}

[[nodiscard]] constexpr bool hasAll(DeviceCapabilities set, DeviceCapabilities required) noexcept {
    return (set & required) == required;
}

[[nodiscard]] constexpr bool hasAny(DeviceCapabilities set, DeviceCapabilities bits) noexcept {
    return (set & bits) != DeviceCapabilities::None;
}

// PCI address of a GPU; Vulkan and HIP both expose it on Linux.
struct PciAddress {
    std::uint32_t domain{0};
    std::uint32_t bus{0};
    std::uint32_t device{0};
    std::uint32_t function{0};

    [[nodiscard]] constexpr auto operator<=>(const PciAddress&) const noexcept = default;
};

// Identity of a physical device across backends and APIs (see sameDevice()).
struct DeviceIdentity {
    // Locally unique id of the adapter; Vulkan and HIP both expose it on Windows.
    std::optional<std::array<std::uint8_t, 8>> luid;
    std::optional<PciAddress> pci;        // when the API exposes it
    std::array<std::uint8_t, 16> uuid{};  // driver device UUID; all zero = unknown
};

struct DeviceInfo {
    std::uint32_t id{0};  // index in the API's enumeration order
    std::string name;
    std::uint32_t vendorId{0};
    DeviceType type{DeviceType::Other};
    std::uint32_t apiVersion{0};  // packed major/minor/patch (VK_MAKE_API_VERSION layout)
    DeviceCapabilities capabilities{DeviceCapabilities::None};
    DeviceIdentity identity;
};

struct BackendRequirements {
    std::uint32_t minApiVersion{0};
    DeviceCapabilities required{DeviceCapabilities::None};
    bool requireDiscrete{true};  // false for presentation: integrated / software devices allowed
};

struct DeviceCandidate {
    DeviceInfo info;
    bool selectable{false};
    std::string reason;  // empty when selectable
};

// Packed API version helpers (same layout as VK_MAKE_API_VERSION, kept here so that the CPU
// libraries do not include Vulkan headers).
[[nodiscard]] constexpr std::uint32_t makeApiVersion(std::uint32_t major, std::uint32_t minor,
                                                     std::uint32_t patch = 0) noexcept {
    return (major << 22U) | (minor << 12U) | patch;
}
[[nodiscard]] constexpr std::uint32_t apiVersionMajor(std::uint32_t v) noexcept {
    return (v >> 22U) & 0x7FU;
}
[[nodiscard]] constexpr std::uint32_t apiVersionMinor(std::uint32_t v) noexcept {
    return (v >> 12U) & 0x3FFU;
}

}  // namespace rtx::render
