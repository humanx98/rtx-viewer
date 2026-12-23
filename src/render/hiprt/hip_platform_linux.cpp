// Linux (ROCm) implementation of hip_platform.hpp.

#include "render/hiprt/hip_platform.hpp"

namespace rtx::render::hiprt {

// Candidates fixed at build time first; the bare names fall back to the executable's RUNPATH
// (feature 004, research R3).
const char** hipLibraries() {
    static std::array<const char*, 3> paths = {RTX_HIP_LIBRARY, "libamdhip64.so", nullptr};
    return paths.data();
}

const char** hiprtcLibraries() {
    static std::array<const char*, 3> paths = {RTX_HIPRTC_LIBRARY, "libhiprtc.so", nullptr};
    return paths.data();
}

void prepareHipLibraries() {}  // the libraries carry their own RUNPATH

oroExternalMemoryHandleDesc externalMemoryDesc(core::NativeHandle handle, std::uint64_t bytes) {
    // The type is set below.  NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization)
    oroExternalMemoryHandleDesc desc{};
    desc.type = oroExternalMemoryHandleTypeOpaqueFd;  // HIP treats both kinds as an fd
    desc.handle.fd = static_cast<int>(handle.value);
    desc.size = bytes;
    desc.flags = 0;
    return desc;
}

std::array<oroExternalSemaphoreHandleDesc, 2> externalSemaphoreDescs(core::NativeHandle handle) {
    // The type is set below.  NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization)
    oroExternalSemaphoreHandleDesc timeline{};
    timeline.type = oroExternalSemaphoreHandleTypeTimelineSemaphoreFd;
    timeline.handle.fd = static_cast<int>(handle.value);
    timeline.flags = 0;
    oroExternalSemaphoreHandleDesc opaque = timeline;
    opaque.type = oroExternalSemaphoreHandleTypeOpaqueFd;
    return {timeline, opaque};
}

}  // namespace rtx::render::hiprt
