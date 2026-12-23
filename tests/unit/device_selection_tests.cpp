#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/device_selection.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <vector>

using Catch::Matchers::ContainsSubstring;
using rtx::core::ErrorCode;
using rtx::render::BackendRequirements;
using rtx::render::defaultDeviceFor;
using rtx::render::DeviceCandidate;
using rtx::render::DeviceCapabilities;
using rtx::render::DeviceIdentity;
using rtx::render::DeviceInfo;
using rtx::render::DeviceType;
using rtx::render::evaluateDevices;
using rtx::render::makeApiVersion;
using rtx::render::matchDevice;
using rtx::render::MatchError;
using rtx::render::PciAddress;
using rtx::render::pickDefaultDevice;
using rtx::render::sameDevice;

namespace {

constexpr DeviceCapabilities kRtCaps =
    DeviceCapabilities::AccelerationStructure | DeviceCapabilities::RayTracingPipeline |
    DeviceCapabilities::BufferDeviceAddress | DeviceCapabilities::DeferredHostOperations |
    DeviceCapabilities::Synchronization2 | DeviceCapabilities::ShaderInt64 |
    DeviceCapabilities::Timestamps;

const BackendRequirements kRequirements{.minApiVersion = makeApiVersion(1, 3), .required = kRtCaps};

DeviceInfo device(std::uint32_t id, const char* name, DeviceType type,
                  DeviceCapabilities caps = kRtCaps, std::uint32_t api = makeApiVersion(1, 4)) {
    return DeviceInfo{.id = id,
                      .name = name,
                      .vendorId = 0x1002,
                      .type = type,
                      .apiVersion = api,
                      .capabilities = caps,
                      .identity = {}};
}

}  // namespace

TEST_CASE("Integrated GPUs are listed but not selectable", "[devices]") {
    const std::vector devices = {device(0, "Renoir", DeviceType::Integrated)};
    const auto candidates = evaluateDevices(devices, kRequirements);
    REQUIRE(candidates.size() == 1);
    CHECK_FALSE(candidates[0].selectable);
    CHECK(candidates[0].reason == "Integrated GPU");
}

TEST_CASE("CPU devices are not selectable", "[devices]") {
    const std::vector devices = {device(0, "llvmpipe", DeviceType::Cpu)};
    const auto candidates = evaluateDevices(devices, kRequirements);
    REQUIRE(candidates.size() == 1);
    CHECK_FALSE(candidates[0].selectable);
    CHECK(candidates[0].reason == "CPU / software device");
}

TEST_CASE("A discrete GPU missing the ray tracing pipeline is rejected with the reason",
          "[devices]") {
    constexpr DeviceCapabilities caps =
        DeviceCapabilities::AccelerationStructure | DeviceCapabilities::BufferDeviceAddress |
        DeviceCapabilities::DeferredHostOperations | DeviceCapabilities::Synchronization2 |
        DeviceCapabilities::ShaderInt64 | DeviceCapabilities::Timestamps;
    const std::vector devices = {device(0, "Old dGPU", DeviceType::Discrete, caps)};
    const auto candidates = evaluateDevices(devices, kRequirements);
    REQUIRE(candidates.size() == 1);
    CHECK_FALSE(candidates[0].selectable);
    CHECK_THAT(candidates[0].reason, ContainsSubstring("VK_KHR_ray_tracing_pipeline"));
}

TEST_CASE("A discrete GPU with an API version below 1.3 is rejected", "[devices]") {
    const std::vector devices = {
        device(0, "Legacy", DeviceType::Discrete, kRtCaps, makeApiVersion(1, 2))};
    const auto candidates = evaluateDevices(devices, kRequirements);
    REQUIRE(candidates.size() == 1);
    CHECK_FALSE(candidates[0].selectable);
    CHECK_THAT(candidates[0].reason, ContainsSubstring("API version"));
    CHECK_THAT(candidates[0].reason, ContainsSubstring("1.2"));
}

TEST_CASE("The first capable discrete GPU is picked and input order is preserved", "[devices]") {
    const std::vector devices = {
        device(0, "Renoir", DeviceType::Integrated),
        device(1, "RX 6800M", DeviceType::Discrete),
        device(2, "llvmpipe", DeviceType::Cpu),
        device(3, "RX 7900", DeviceType::Discrete),
    };
    const auto candidates = evaluateDevices(devices, kRequirements);
    REQUIRE(candidates.size() == 4);
    CHECK(candidates[0].info.name == "Renoir");
    CHECK(candidates[1].info.name == "RX 6800M");
    CHECK(candidates[2].info.name == "llvmpipe");
    CHECK(candidates[3].info.name == "RX 7900");
    CHECK(candidates[1].selectable);
    CHECK(candidates[1].reason.empty());
    CHECK(candidates[3].selectable);

    const auto picked = pickDefaultDevice(candidates);
    REQUIRE(picked.has_value());
    CHECK(picked->id == 1);
    CHECK(picked->name == "RX 6800M");
}

TEST_CASE("No capable device yields an error listing every device with its reason", "[devices]") {
    const std::vector devices = {
        device(0, "Renoir", DeviceType::Integrated),
        device(1, "llvmpipe", DeviceType::Cpu),
    };
    const auto candidates = evaluateDevices(devices, kRequirements);
    const auto picked = pickDefaultDevice(candidates);
    REQUIRE_FALSE(picked.has_value());
    CHECK(picked.error().code == ErrorCode::NoCapableDevice);
    CHECK_THAT(picked.error().message, ContainsSubstring("Renoir: Integrated GPU"));
    CHECK_THAT(picked.error().message, ContainsSubstring("llvmpipe: CPU / software device"));
}

TEST_CASE("An empty device list yields NoCapableDevice", "[devices]") {
    const auto picked = pickDefaultDevice(std::vector<rtx::render::DeviceCandidate>{});
    REQUIRE_FALSE(picked.has_value());
    CHECK(picked.error().code == ErrorCode::NoCapableDevice);
}

// ---- feature 003: identity, presentation policy, matching, default device -----------------------

namespace {

DeviceInfo withPci(DeviceInfo d, std::uint32_t bus) {
    d.identity.pci = PciAddress{.domain = 0, .bus = bus, .device = 0, .function = 0};
    return d;
}

DeviceInfo withLuid(DeviceInfo d, std::uint8_t first) {
    d.identity.luid.emplace().front() = first;
    return d;
}

DeviceInfo withUuid(DeviceInfo d, std::uint8_t first) {
    d.identity.uuid[0] = first;
    return d;
}

}  // namespace

TEST_CASE("sameDevice compares PCI addresses first, then UUIDs, then names", "[devices]") {
    const DeviceInfo a = withPci(device(0, "Card A", DeviceType::Discrete), 7);
    const DeviceInfo b = withPci(device(1, "Card B (other name)", DeviceType::Discrete), 7);
    const DeviceInfo c = withPci(device(2, "Card A", DeviceType::Discrete), 3);
    CHECK(sameDevice(a, b));        // same PCI, different names
    CHECK_FALSE(sameDevice(a, c));  // different PCI, same name

    const DeviceInfo u1 = withUuid(device(3, "X", DeviceType::Discrete), 9);
    const DeviceInfo u2 = withUuid(device(4, "Y", DeviceType::Discrete), 9);
    const DeviceInfo u3 = withUuid(device(5, "X", DeviceType::Discrete), 1);
    CHECK(sameDevice(u1, u2));  // one side without PCI: UUIDs compared
    CHECK_FALSE(sameDevice(u1, u3));

    const DeviceInfo n1 = device(6, "llvmpipe", DeviceType::Cpu);
    const DeviceInfo n2 = device(7, "llvmpipe", DeviceType::Cpu);
    const DeviceInfo n3 = device(8, "other", DeviceType::Cpu);
    CHECK(sameDevice(n1, n2));  // both unknown: names compared
    CHECK_FALSE(sameDevice(n1, n3));
}

TEST_CASE("sameDevice prefers the LUID when both devices have one", "[devices]") {
    // Windows: HIP reports LUID and PCI address, Vulkan the LUID and a UUID of its own format.
    const DeviceInfo hip = withPci(withLuid(device(0, "Card", DeviceType::Discrete), 5), 3);
    const DeviceInfo vulkan = withUuid(withLuid(device(1, "Card", DeviceType::Discrete), 5), 9);
    const DeviceInfo twin = withUuid(withLuid(device(2, "Card", DeviceType::Discrete), 6), 8);
    CHECK(sameDevice(hip, vulkan));
    CHECK_FALSE(sameDevice(hip, twin));  // same name, another adapter

    // A LUID on one side only is ignored: the PCI address decides.
    const DeviceInfo pciOnly = withPci(device(3, "Other name", DeviceType::Discrete), 3);
    CHECK(sameDevice(hip, pciOnly));
}

TEST_CASE("Presentation policy allows integrated and software devices", "[devices]") {
    const BackendRequirements presentation{.minApiVersion = makeApiVersion(1, 3),
                                           .required = DeviceCapabilities::BufferDeviceAddress,
                                           .requireDiscrete = false};
    const std::vector devices = {device(0, "Renoir", DeviceType::Integrated),
                                 device(1, "RX 6800M", DeviceType::Discrete),
                                 device(2, "llvmpipe", DeviceType::Cpu)};
    const auto present = evaluateDevices(devices, presentation);
    CHECK(present[0].selectable);
    CHECK(present[1].selectable);
    CHECK(present[2].selectable);

    const auto render = evaluateDevices(devices, kRequirements);  // requireDiscrete = true
    CHECK_FALSE(render[0].selectable);
    CHECK(render[0].reason == "Integrated GPU");
    CHECK(render[1].selectable);
    CHECK_FALSE(render[2].selectable);
    CHECK(render[2].reason == "CPU / software device");
}

TEST_CASE("matchDevice finds exactly one device by case-insensitive substring", "[devices]") {
    const std::vector devices = {
        device(0, "AMD Radeon Graphics (RADV RENOIR)", DeviceType::Integrated),
        device(1, "AMD Radeon RX 6800M (RADV NAVI22)", DeviceType::Discrete),
        device(2, "llvmpipe (LLVM 21.1.8, 256 bits)", DeviceType::Cpu),
    };
    const auto one = matchDevice(devices, "6800");
    REQUIRE(one.has_value());
    CHECK(*one == 1);
    CHECK(matchDevice(devices, "rx 6800m") == 1U);
    CHECK(matchDevice(devices, "LLVMPIPE") == 2U);

    const auto many = matchDevice(devices, "radeon");
    REQUIRE_FALSE(many.has_value());
    CHECK(many.error() == MatchError::Ambiguous);

    const auto none = matchDevice(devices, "nvidia");
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error() == MatchError::None);

    CHECK(matchDevice(devices, "").error() == MatchError::None);
}

TEST_CASE("defaultDeviceFor keeps the physical GPU when selectable", "[devices]") {
    const DeviceInfo current = withPci(device(9, "RX 6800M (HIP)", DeviceType::Discrete), 7);
    const std::vector devices = {withPci(device(0, "Renoir", DeviceType::Integrated), 3),
                                 withPci(device(1, "RX 6800M", DeviceType::Discrete), 7),
                                 withPci(device(2, "RX 7900", DeviceType::Discrete), 9)};
    const auto candidates = evaluateDevices(devices, kRequirements);
    CHECK(defaultDeviceFor(candidates, &current) == 1U);

    // Same identity but not selectable for this backend -> first selectable.
    const DeviceInfo onRenoir = withPci(device(9, "Renoir (HIP)", DeviceType::Integrated), 3);
    CHECK(defaultDeviceFor(candidates, &onRenoir) == 1U);

    // No current device -> first selectable.
    CHECK(defaultDeviceFor(candidates, nullptr) == 1U);

    // Nothing selectable -> nullopt.
    const std::vector none = {withPci(device(0, "Renoir", DeviceType::Integrated), 3)};
    CHECK_FALSE(defaultDeviceFor(evaluateDevices(none, kRequirements), &current).has_value());
}
