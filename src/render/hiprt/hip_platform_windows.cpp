// Windows implementation of hip_platform.hpp.

#include "core/log.hpp"
#include "render/hiprt/hip_platform.hpp"

#include <windows.h>

#include <filesystem>

namespace rtx::render::hiprt {

namespace {

// Loads a library together with its dependencies from its own directory and keeps it loaded; a
// later LoadLibrary of the same path, as hipew does it, returns this module. Nothing is loaded
// when the file is missing: the caller then reports the runtime as not found.
void preload(const std::filesystem::path& library) {
    std::filesystem::path native = library;
    native.make_preferred();  // the loader does not accept forward slashes with these flags
    std::error_code ec;
    if (!std::filesystem::exists(native, ec)) {
        return;
    }
    if (::LoadLibraryExW(native.c_str(), nullptr,
                         LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS) ==
        nullptr) {
        core::logWarn("HIPRT: cannot load {} (Windows error {})", native.string(),
                      ::GetLastError());
    }
}

}  // namespace

// The library names carry versions, so there is no generic name to fall back to except the
// runtime that the display driver installs.
const char** hipLibraries() {
    static std::array<const char*, 3> paths = {RTX_HIP_LIBRARY, "amdhip64_7.dll", nullptr};
    return paths.data();
}

const char** hiprtcLibraries() {
    static std::array<const char*, 2> paths = {RTX_HIPRTC_LIBRARY, nullptr};
    return paths.data();
}

void prepareHipLibraries() {
    const std::filesystem::path hip{RTX_HIP_LIBRARY};
    // hiprtc opens the compiler library by name on first use.
    preload(hip.parent_path() / "amd_comgr.dll");
    preload(hip);
    preload(std::filesystem::path{RTX_HIPRTC_LIBRARY});
}

oroExternalMemoryHandleDesc externalMemoryDesc(core::NativeHandle handle, std::uint64_t bytes) {
    // The type is set below.  NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization)
    oroExternalMemoryHandleDesc desc{};
    desc.type = oroExternalMemoryHandleTypeOpaqueWin32;
    desc.handle.win32.handle =
        reinterpret_cast<void*>(handle.value);  // NOLINT(performance-no-int-to-ptr)
    desc.size = bytes;
    desc.flags = 0;
    return desc;
}

std::array<oroExternalSemaphoreHandleDesc, 2> externalSemaphoreDescs(core::NativeHandle handle) {
    // The type is set below.  NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization)
    oroExternalSemaphoreHandleDesc timeline{};
    timeline.type = oroExternalSemaphoreHandleTypeTimelineSemaphoreWin32;
    timeline.handle.win32.handle =
        reinterpret_cast<void*>(handle.value);  // NOLINT(performance-no-int-to-ptr)
    timeline.flags = 0;
    oroExternalSemaphoreHandleDesc opaque = timeline;
    opaque.type = oroExternalSemaphoreHandleTypeOpaqueWin32;
    return {timeline, opaque};
}

}  // namespace rtx::render::hiprt
