#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/device_selection.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <vector>

using Catch::Matchers::ContainsSubstring;
using rtx::core::ErrorCode;
using rtx::render::BackendRequirements;
using rtx::render::DeviceCapabilities;
using rtx::render::DeviceInfo;
using rtx::render::DeviceType;
using rtx::render::evaluateDevices;
using rtx::render::makeApiVersion;
using rtx::render::pickDefaultDevice;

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
                      .capabilities = caps};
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
