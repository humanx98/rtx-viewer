#include "render/hiprt/hip_runtime.hpp"

#include "core/log.hpp"
#include "render/hiprt/hip_platform.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

namespace rtx::render::hiprt {

namespace {

// A fixed-size, possibly unterminated char array of hipDeviceProp_t as a string.
[[nodiscard]] std::string fixedString(std::span<const char> chars) {
    return std::string{std::string_view{chars.data(), strnlen(chars.data(), chars.size())}};
}

// The adapter LUID; HIP leaves it zero where the platform has none (Linux).
[[nodiscard]] std::optional<std::array<std::uint8_t, 8>> luidOf(const oroDeviceProp& props) {
    std::array<std::uint8_t, 8> luid{};
    static_assert(sizeof(props.luid) == sizeof(luid));
    std::memcpy(luid.data(), &props.luid, sizeof(luid));
    if (std::ranges::all_of(luid, [](std::uint8_t v) { return v == 0; })) {
        return std::nullopt;
    }
    return luid;
}

}  // namespace

HipRuntime& HipRuntime::instance() {
    static HipRuntime runtime;
    return runtime;
}

void HipRuntime::initialize() {
    initialized_ = true;

    // hipew initialises once per process.
    prepareHipLibraries();
    if (oroInitialize(ORO_API_HIP, 0, hipLibraries(), hiprtcLibraries()) != ORO_SUCCESS) {
        error_ = core::Error{.code = core::ErrorCode::NoCapableDevice,
                             .message = "HIP runtime not found"};
        core::logWarn("HIPRT: HIP runtime not found (looked in {})", RTX_HIP_LIB_DIR);
        return;
    }
    if (const oroError_t e = oroInit(0); e != oroSuccess) {
        error_ =
            core::Error{.code = core::ErrorCode::NoCapableDevice,
                        .message = "HIP runtime not found: hipInit failed: " + hipErrorText(e)};
        core::logWarn("HIPRT: {}", error_->message);
        return;
    }
    int count = 0;
    if (const oroError_t e = oroGetDeviceCount(&count); e != oroSuccess || count <= 0) {
        error_ = core::Error{.code = core::ErrorCode::NoCapableDevice, .message = "No HIP devices"};
        return;
    }
    int runtimeVersion = 0;
    (void)oroRuntimeGetVersion(&runtimeVersion);

    for (int i = 0; i < count; ++i) {
        oroDevice device = 0;
        if (oroDeviceGet(&device, i) != oroSuccess) {
            continue;
        }
        oroDeviceProp props{};
        if (oroGetDeviceProperties(&props, device) != oroSuccess) {
            continue;
        }
        const HipDeviceDescription description{
            .name = fixedString(props.name),
            .integrated = props.integrated != 0,
            .pciDomain = static_cast<std::uint32_t>(props.pciDomainID),
            .pciBus = static_cast<std::uint32_t>(props.pciBusID),
            .pciDevice = static_cast<std::uint32_t>(props.pciDeviceID),
            .luid = luidOf(props),
            .runtimeVersion = static_cast<std::uint32_t>(runtimeVersion),
        };
        devices_.push_back(
            describeHipDevice(static_cast<std::uint32_t>(devices_.size()), description));
        rawDevices_.push_back(device);
        archNames_.push_back(fixedString(props.gcnArchName));
        contexts_.push_back(nullptr);
    }
    if (devices_.empty()) {
        error_ = core::Error{.code = core::ErrorCode::NoCapableDevice, .message = "No HIP devices"};
    }
}

std::expected<std::span<const DeviceInfo>, core::Error> HipRuntime::devices() {
    if (!initialized_) {
        initialize();
    }
    if (error_) {
        return std::unexpected(*error_);
    }
    return std::span<const DeviceInfo>{devices_};
}

oroDevice HipRuntime::rawDevice(std::uint32_t ordinal) const {
    return rawDevices_.at(ordinal);
}

const std::string& HipRuntime::gcnArchName(std::uint32_t ordinal) const {
    return archNames_.at(ordinal);
}

std::expected<oroCtx, core::Error> HipRuntime::primaryContext(std::uint32_t ordinal) {
    oroCtx& ctx = contexts_.at(ordinal);
    if (ctx == nullptr) {
        oroCtx_t raw = nullptr;
        RTX_HIP_TRY(oroDevicePrimaryCtxRetain(&raw, oroGetRawDevice(rawDevices_.at(ordinal))),
                    "hipDevicePrimaryCtxRetain");
        RTX_HIP_TRY(oroCtxCreateFromRaw(&ctx, ORO_API_HIP, raw), "oroCtxCreateFromRaw");
    }
    return ctx;
}

}  // namespace rtx::render::hiprt
