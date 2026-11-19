#include "core/error.hpp"
#include "render/backend_registry.hpp"
#include "render/device_info.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <optional>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using rtx::core::ErrorCode;
using rtx::render::backendDescriptor;
using rtx::render::BackendDeviceList;
using rtx::render::BackendId;
using rtx::render::chooseStartupBackend;
using rtx::render::DeviceCapabilities;
using rtx::render::DeviceInfo;
using rtx::render::DeviceType;
using rtx::render::evaluateBackends;
using rtx::render::kBackendCount;
using rtx::render::knownBackends;
using rtx::render::makeApiVersion;
using rtx::render::parseBackendId;

namespace {

constexpr DeviceCapabilities kCommon =
    DeviceCapabilities::AccelerationStructure | DeviceCapabilities::BufferDeviceAddress |
    DeviceCapabilities::DeferredHostOperations | DeviceCapabilities::Synchronization2 |
    DeviceCapabilities::ShaderInt64 | DeviceCapabilities::Timestamps |
    DeviceCapabilities::DynamicRendering;
constexpr DeviceCapabilities kBoth =
    kCommon | DeviceCapabilities::RayTracingPipeline | DeviceCapabilities::RayQuery;

DeviceInfo device(std::uint32_t id, const char* name, DeviceType type, DeviceCapabilities caps) {
    return DeviceInfo{.id = id,
                      .name = name,
                      .vendorId = 0x1002,
                      .type = type,
                      .apiVersion = makeApiVersion(1, 4),
                      .capabilities = caps,
                      .identity = {}};
}

// Both Vulkan backends share one device list.
std::vector<BackendDeviceList> vulkanLists(std::vector<DeviceInfo> devices) {
    return {BackendDeviceList{
                .id = BackendId::VulkanRtPipeline, .devices = devices, .unavailableReason = {}},
            BackendDeviceList{.id = BackendId::VulkanRayQuery,
                              .devices = std::move(devices),
                              .unavailableReason = {}}};
}

}  // namespace

TEST_CASE("Known backends are listed in a fixed order with their names", "[backends]") {
    const auto backends = knownBackends();
    REQUIRE(backends.size() == kBackendCount);
    CHECK(backends[0].id == BackendId::VulkanRtPipeline);
    CHECK(backends[0].name == "Vulkan RT pipeline");
    CHECK(backends[0].cliId == "vulkan-rt");
    CHECK(backends[0].preparationText.empty());
    CHECK(backends[1].id == BackendId::VulkanRayQuery);
    CHECK(backends[1].name == "Vulkan ray query");
    CHECK(backends[1].cliId == "vulkan-rq");
    CHECK(backendDescriptor(BackendId::VulkanRayQuery).id == BackendId::VulkanRayQuery);
    CHECK(backendDescriptor(BackendId::VulkanRtPipeline).id == BackendId::VulkanRtPipeline);
#ifdef RTX_HAVE_HIPRT
    REQUIRE(backends.size() == 3);
    CHECK(backends[2].id == BackendId::Hiprt);
    CHECK(backends[2].name == "HIPRT");
    CHECK(backends[2].cliId == "hiprt");
    CHECK(backends[2].preparationText == "Compiling HIPRT kernels…");
    CHECK(backends[2].requirements.required == DeviceCapabilities::Hip);
    CHECK(backends[2].requirements.requireDiscrete);
#else
    REQUIRE(backends.size() == 2);
#endif
}

TEST_CASE("Both Vulkan backends are supported on a dual-capable discrete GPU", "[backends]") {
    const auto avail =
        evaluateBackends(vulkanLists({device(1, "RX 6800M", DeviceType::Discrete, kBoth)}));
    REQUIRE(avail.size() == kBackendCount);
    CHECK(avail[0].supported);
    CHECK(avail[0].reason.empty());
    CHECK(avail[1].supported);
    CHECK(avail[1].reason.empty());
}

TEST_CASE("A backend without a device list reads No devices", "[backends]") {
    const auto avail = evaluateBackends(std::vector<BackendDeviceList>{});
    REQUIRE(avail.size() == kBackendCount);
    for (const auto& a : avail) {
        CHECK_FALSE(a.supported);
        CHECK(a.reason == "No devices");
    }
}

TEST_CASE("An unavailable list reports its reason verbatim", "[backends]") {
    std::vector<BackendDeviceList> lists =
        vulkanLists({device(1, "dGPU", DeviceType::Discrete, kBoth)});
    lists[1].devices.clear();
    lists[1].unavailableReason = "HIP runtime not found";
    const auto avail = evaluateBackends(lists);
    CHECK(avail[0].supported);
    CHECK_FALSE(avail[1].supported);
    CHECK(avail[1].reason == "HIP runtime not found");
}

TEST_CASE("A GPU without ray query reports the missing extension", "[backends]") {
    const auto avail = evaluateBackends(vulkanLists({device(
        1, "dGPU", DeviceType::Discrete, kCommon | DeviceCapabilities::RayTracingPipeline)}));
    CHECK(avail[0].supported);
    CHECK_FALSE(avail[1].supported);
    CHECK_THAT(avail[1].reason, ContainsSubstring("VK_KHR_ray_query"));
}

TEST_CASE("An integrated GPU supports neither Vulkan backend", "[backends]") {
    const auto avail =
        evaluateBackends(vulkanLists({device(0, "Renoir", DeviceType::Integrated, kBoth)}));
    CHECK_FALSE(avail[0].supported);
    CHECK_THAT(avail[0].reason, ContainsSubstring("Renoir: Integrated GPU"));
    CHECK_FALSE(avail[1].supported);
}

TEST_CASE("Default startup order picks the RT pipeline on a dual-capable dGPU", "[backends]") {
    const auto lists = vulkanLists({device(0, "Renoir", DeviceType::Integrated, kBoth),
                                    device(1, "RX 6800M", DeviceType::Discrete, kBoth)});
    const auto choice = chooseStartupBackend(lists, std::nullopt);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRtPipeline);
    CHECK(choice->device.id == 1);
}

TEST_CASE("Ray query is chosen when the only dGPU lacks the RT pipeline", "[backends]") {
    const auto lists = vulkanLists(
        {device(0, "dGPU", DeviceType::Discrete, kCommon | DeviceCapabilities::RayQuery)});
    const auto choice = chooseStartupBackend(lists, std::nullopt);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRayQuery);
}

TEST_CASE("A preferred backend is honoured when supported", "[backends]") {
    const auto lists = vulkanLists({device(0, "RX 6800M", DeviceType::Discrete, kBoth)});
    const auto choice = chooseStartupBackend(lists, BackendId::VulkanRayQuery);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRayQuery);
}

TEST_CASE("An unsupported preferred backend falls back to the default order", "[backends]") {
    const auto lists = vulkanLists({device(0, "dGPU", DeviceType::Discrete,
                                           kCommon | DeviceCapabilities::RayTracingPipeline)});
    const auto choice = chooseStartupBackend(lists, BackendId::VulkanRayQuery);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRtPipeline);
}

TEST_CASE("No capable device yields NoCapableDevice naming every backend", "[backends]") {
    const auto lists = vulkanLists({device(0, "Renoir", DeviceType::Integrated, kBoth),
                                    device(1, "llvmpipe", DeviceType::Cpu, kBoth)});
    const auto choice = chooseStartupBackend(lists, std::nullopt);
    REQUIRE_FALSE(choice.has_value());
    CHECK(choice.error().code == ErrorCode::NoCapableDevice);
    CHECK_THAT(choice.error().message, ContainsSubstring("Vulkan RT pipeline"));
    CHECK_THAT(choice.error().message, ContainsSubstring("Vulkan ray query"));
    CHECK_THAT(choice.error().message, ContainsSubstring("Renoir"));
#ifdef RTX_HAVE_HIPRT
    CHECK_THAT(choice.error().message, ContainsSubstring("HIPRT: no devices found"));
#endif
}

#ifdef RTX_HAVE_HIPRT
TEST_CASE("HIPRT is supported by a discrete HIP device and disabled by an integrated one",
          "[backends][hiprt]") {
    std::vector<BackendDeviceList> lists =
        vulkanLists({device(0, "RX 6800M", DeviceType::Discrete, kBoth)});
    lists.push_back(
        BackendDeviceList{.id = BackendId::Hiprt,
                          .devices = {device(0, "AMD Radeon Graphics", DeviceType::Integrated,
                                             DeviceCapabilities::Hip),
                                      device(1, "AMD Radeon RX 6800M", DeviceType::Discrete,
                                             DeviceCapabilities::Hip)},
                          .unavailableReason = {}});
    const auto avail = evaluateBackends(lists);
    REQUIRE(avail.size() == 3);
    CHECK(avail[2].supported);

    lists.back().devices.pop_back();
    const auto only = evaluateBackends(lists);
    CHECK_FALSE(only[2].supported);
    CHECK_THAT(only[2].reason, ContainsSubstring("AMD Radeon Graphics: Integrated GPU"));
}

TEST_CASE("HIPRT is used at startup only when preferred or when Vulkan is unsupported",
          "[backends][hiprt]") {
    std::vector<BackendDeviceList> lists =
        vulkanLists({device(0, "RX 6800M", DeviceType::Discrete, kBoth)});
    lists.push_back(
        BackendDeviceList{.id = BackendId::Hiprt,
                          .devices = {device(0, "AMD Radeon RX 6800M", DeviceType::Discrete,
                                             DeviceCapabilities::Hip)},
                          .unavailableReason = {}});
    CHECK(chooseStartupBackend(lists, std::nullopt)->backend == BackendId::VulkanRtPipeline);
    const auto preferred = chooseStartupBackend(lists, BackendId::Hiprt);
    REQUIRE(preferred.has_value());
    CHECK(preferred->backend == BackendId::Hiprt);
    CHECK(preferred->device.name == "AMD Radeon RX 6800M");

    lists[0].devices = {device(0, "Renoir", DeviceType::Integrated, kBoth)};
    lists[1].devices = lists[0].devices;
    CHECK(chooseStartupBackend(lists, std::nullopt)->backend == BackendId::Hiprt);
}
#endif

TEST_CASE("parseBackendId matches cli ids case-insensitively", "[backends]") {
    CHECK(parseBackendId("vulkan-rt") == BackendId::VulkanRtPipeline);
    CHECK(parseBackendId("VULKAN-RQ") == BackendId::VulkanRayQuery);
#ifdef RTX_HAVE_HIPRT
    CHECK(parseBackendId("HIPRT") == BackendId::Hiprt);
#else
    CHECK_FALSE(parseBackendId("hiprt").has_value());
#endif
    CHECK_FALSE(parseBackendId("").has_value());
}
