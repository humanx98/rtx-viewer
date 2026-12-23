#include "render/device_info.hpp"
#include "render/device_selection.hpp"
#include "render/hiprt/support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/gtc/matrix_transform.hpp>

using rtx::render::DeviceCapabilities;
using rtx::render::DeviceInfo;
using rtx::render::DeviceType;
using rtx::render::makeApiVersion;
using rtx::render::PciAddress;
using rtx::render::sameDevice;
using rtx::render::hiprt::describeHipDevice;
using rtx::render::hiprt::frameMatrix;
using rtx::render::hiprt::HipDeviceDescription;

namespace {

HipDeviceDescription rx6800m() {
    return HipDeviceDescription{.name = "AMD Radeon RX 6800M",
                                .integrated = false,
                                .pciDomain = 0,
                                .pciBus = 3,
                                .pciDevice = 0,
                                .luid = std::nullopt,
                                .runtimeVersion = 71600000};
}

}  // namespace

TEST_CASE("describeHipDevice maps a discrete HIP device", "[hiprt]") {
    const DeviceInfo info = describeHipDevice(1, rx6800m());
    CHECK(info.id == 1);
    CHECK(info.name == "AMD Radeon RX 6800M");
    CHECK(info.vendorId == 0x1002);
    CHECK(info.type == DeviceType::Discrete);
    CHECK(info.apiVersion == makeApiVersion(7, 16));
    CHECK(info.capabilities == DeviceCapabilities::Hip);
    REQUIRE(info.identity.pci.has_value());
    CHECK(*info.identity.pci == PciAddress{.domain = 0, .bus = 3, .device = 0, .function = 0});
    for (const auto byte : info.identity.uuid) {
        CHECK(byte == 0);
    }
}

TEST_CASE("describeHipDevice passes the LUID on when HIP reports one", "[hiprt]") {
    HipDeviceDescription d = rx6800m();
    CHECK_FALSE(describeHipDevice(0, d).identity.luid.has_value());
    d.luid = {0x00, 0x0D, 0x01, 0x00, 0, 0, 0, 0};
    CHECK(describeHipDevice(0, d).identity.luid == d.luid);
}

TEST_CASE("describeHipDevice marks APUs as integrated", "[hiprt]") {
    HipDeviceDescription d = rx6800m();
    d.name = "AMD Radeon Graphics";
    d.integrated = true;
    d.pciBus = 7;
    CHECK(describeHipDevice(0, d).type == DeviceType::Integrated);
}

TEST_CASE("A HIP device and a Vulkan device with the same PCI address are the same GPU",
          "[hiprt]") {
    const DeviceInfo hip = describeHipDevice(0, rx6800m());
    const DeviceInfo vulkan{
        .id = 1,
        .name = "AMD Radeon RX 6800M (RADV NAVI22)",
        .vendorId = 0x1002,
        .type = DeviceType::Discrete,
        .apiVersion = makeApiVersion(1, 4),
        .capabilities = DeviceCapabilities::RayQuery,
        .identity = {.luid = std::nullopt,
                     .pci = PciAddress{.domain = 0, .bus = 3, .device = 0, .function = 0},
                     .uuid = {}},
    };
    CHECK(sameDevice(hip, vulkan));
}

TEST_CASE("frameMatrix is the row-major 3x4 of the placement", "[hiprt]") {
    const glm::mat4 placement = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 2.0F, 3.0F}) *
                                glm::scale(glm::mat4{1.0F}, glm::vec3{0.5F, 0.25F, 2.0F});
    const auto m = frameMatrix(placement);
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 4; ++c) {
            CHECK(m[r * 4 + c] == placement[static_cast<int>(c)][static_cast<int>(r)]);
        }
    }
    CHECK(m[3] == 1.0F);
    CHECK(m[7] == 2.0F);
    CHECK(m[11] == 3.0F);
    CHECK(m[0] == 0.5F);
    CHECK(m[5] == 0.25F);
    CHECK(m[10] == 2.0F);
}
