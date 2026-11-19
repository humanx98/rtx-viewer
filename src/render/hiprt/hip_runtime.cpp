#include "render/hiprt/hip_runtime.hpp"

#include "core/log.hpp"

#include <array>
#include <cstring>

namespace rtx::render::hiprt {

HipRuntime& HipRuntime::instance() {
    static HipRuntime runtime;
    return runtime;
}

void HipRuntime::initialize() {
    initialized_ = true;

    // Candidates fixed at build time first; the bare names fall back to the executable's
    // RUNPATH (research R3). hipew initialises once per process.
    static const std::string hipPath = std::string{RTX_HIP_LIB_DIR} + "/libamdhip64.so";
    static const std::string hiprtcPath = std::string{RTX_HIP_LIB_DIR} + "/libhiprtc.so";
    static std::array<const char*, 3> hipPaths = {hipPath.c_str(), "libamdhip64.so", nullptr};
    static std::array<const char*, 3> hiprtcPaths = {hiprtcPath.c_str(), "libhiprtc.so", nullptr};
    if (oroInitialize(ORO_API_HIP, 0, hipPaths.data(), hiprtcPaths.data()) != ORO_SUCCESS) {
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
            .name = std::string{props.name, strnlen(props.name, sizeof(props.name))},
            .integrated = props.integrated != 0,
            .pciDomain = static_cast<std::uint32_t>(props.pciDomainID),
            .pciBus = static_cast<std::uint32_t>(props.pciBusID),
            .pciDevice = static_cast<std::uint32_t>(props.pciDeviceID),
            .runtimeVersion = static_cast<std::uint32_t>(runtimeVersion),
        };
        devices_.push_back(
            describeHipDevice(static_cast<std::uint32_t>(devices_.size()), description));
        rawDevices_.push_back(device);
        archNames_.emplace_back(props.gcnArchName,
                                strnlen(props.gcnArchName, sizeof(props.gcnArchName)));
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

}  // namespace rtx::render::hiprt
