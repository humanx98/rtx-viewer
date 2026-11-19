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
using rtx::render::BackendId;
using rtx::render::chooseStartupBackend;
using rtx::render::DeviceCapabilities;
using rtx::render::DeviceInfo;
using rtx::render::DeviceType;
using rtx::render::evaluateBackends;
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

}  // namespace

TEST_CASE("Known backends are listed in a fixed order with their names", "[backends]") {
    const auto backends = knownBackends();
    REQUIRE(backends.size() == 2);
    CHECK(backends[0].id == BackendId::VulkanRtPipeline);
    CHECK(backends[0].name == "Vulkan RT pipeline");
    CHECK(backends[0].cliId == "vulkan-rt");
    CHECK(backends[1].id == BackendId::VulkanRayQuery);
    CHECK(backends[1].name == "Vulkan ray query");
    CHECK(backends[1].cliId == "vulkan-rq");
    CHECK(backendDescriptor(BackendId::VulkanRayQuery).id == BackendId::VulkanRayQuery);
    CHECK(backendDescriptor(BackendId::VulkanRtPipeline).id == BackendId::VulkanRtPipeline);
}

TEST_CASE("Both backends are supported on a dual-capable discrete GPU", "[backends]") {
    const auto avail = evaluateBackends(device(1, "RX 6800M", DeviceType::Discrete, kBoth));
    REQUIRE(avail.size() == 2);
    CHECK(avail[0].supported);
    CHECK(avail[0].reason.empty());
    CHECK(avail[1].supported);
    CHECK(avail[1].reason.empty());
}

TEST_CASE("A GPU without ray query reports the missing extension", "[backends]") {
    const auto avail = evaluateBackends(
        device(1, "dGPU", DeviceType::Discrete, kCommon | DeviceCapabilities::RayTracingPipeline));
    REQUIRE(avail.size() == 2);
    CHECK(avail[0].supported);
    CHECK_FALSE(avail[1].supported);
    CHECK_THAT(avail[1].reason, ContainsSubstring("VK_KHR_ray_query"));
}

TEST_CASE("A GPU without the ray tracing pipeline reports it", "[backends]") {
    const auto avail = evaluateBackends(
        device(1, "dGPU", DeviceType::Discrete, kCommon | DeviceCapabilities::RayQuery));
    CHECK_FALSE(avail[0].supported);
    CHECK_THAT(avail[0].reason, ContainsSubstring("VK_KHR_ray_tracing_pipeline"));
    CHECK(avail[1].supported);
}

TEST_CASE("An integrated GPU supports neither backend", "[backends]") {
    const auto avail = evaluateBackends(device(0, "Renoir", DeviceType::Integrated, kBoth));
    CHECK_FALSE(avail[0].supported);
    CHECK_THAT(avail[0].reason, ContainsSubstring("Integrated GPU"));
    CHECK_FALSE(avail[1].supported);
    CHECK_THAT(avail[1].reason, ContainsSubstring("Integrated GPU"));
}

TEST_CASE("Default startup order picks the RT pipeline on a dual-capable dGPU", "[backends]") {
    const std::vector devices = {device(0, "Renoir", DeviceType::Integrated, kBoth),
                                 device(1, "RX 6800M", DeviceType::Discrete, kBoth)};
    const auto choice = chooseStartupBackend(devices, std::nullopt);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRtPipeline);
    CHECK(choice->device.id == 1);
}

TEST_CASE("Ray query is chosen when the only dGPU lacks the RT pipeline", "[backends]") {
    const std::vector devices = {
        device(0, "dGPU", DeviceType::Discrete, kCommon | DeviceCapabilities::RayQuery)};
    const auto choice = chooseStartupBackend(devices, std::nullopt);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRayQuery);
}

TEST_CASE("A preferred backend is honoured when supported", "[backends]") {
    const std::vector devices = {device(0, "RX 6800M", DeviceType::Discrete, kBoth)};
    const auto choice = chooseStartupBackend(devices, BackendId::VulkanRayQuery);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRayQuery);
}

TEST_CASE("An unsupported preferred backend falls back to the default order", "[backends]") {
    const std::vector devices = {
        device(0, "dGPU", DeviceType::Discrete, kCommon | DeviceCapabilities::RayTracingPipeline)};
    const auto choice = chooseStartupBackend(devices, BackendId::VulkanRayQuery);
    REQUIRE(choice.has_value());
    CHECK(choice->backend == BackendId::VulkanRtPipeline);
}

TEST_CASE("No capable device yields NoCapableDevice naming both backends", "[backends]") {
    const std::vector devices = {device(0, "Renoir", DeviceType::Integrated, kBoth),
                                 device(1, "llvmpipe", DeviceType::Cpu, kBoth)};
    const auto choice = chooseStartupBackend(devices, std::nullopt);
    REQUIRE_FALSE(choice.has_value());
    CHECK(choice.error().code == ErrorCode::NoCapableDevice);
    CHECK_THAT(choice.error().message, ContainsSubstring("Vulkan RT pipeline"));
    CHECK_THAT(choice.error().message, ContainsSubstring("Vulkan ray query"));
    CHECK_THAT(choice.error().message, ContainsSubstring("Renoir"));
}

TEST_CASE("parseBackendId matches cli ids case-insensitively", "[backends]") {
    CHECK(parseBackendId("vulkan-rt") == BackendId::VulkanRtPipeline);
    CHECK(parseBackendId("VULKAN-RQ") == BackendId::VulkanRayQuery);
    CHECK_FALSE(parseBackendId("hiprt").has_value());
    CHECK_FALSE(parseBackendId("").has_value());
}
