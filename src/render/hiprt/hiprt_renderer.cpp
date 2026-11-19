#include "render/hiprt/hiprt_renderer.hpp"

#include "render/backend_registry.hpp"
#include "render/hiprt/hip_runtime.hpp"

#include <filesystem>
#include <system_error>

namespace rtx::render::hiprt {

BackendRequirements requirements() {
    return backendDescriptor(BackendId::Hiprt).requirements;
}

std::expected<std::vector<DeviceInfo>, core::Error> enumerateHipDevices() {
    auto devices = HipRuntime::instance().devices();
    if (!devices) {
        return std::unexpected(devices.error());
    }
    return std::vector<DeviceInfo>{devices->begin(), devices->end()};
}

std::filesystem::path kernelCacheDirectory() {
    std::error_code ec;
    const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec) {
        return std::filesystem::path{"hiprt_cache"};
    }
    return exe.parent_path() / "hiprt_cache";
}

bool kernelCacheWarm() {
    std::error_code ec;
    const auto dir = kernelCacheDirectory();
    if (!std::filesystem::is_directory(dir, ec)) {
        return false;
    }
    for (const auto& entry : std::filesystem::directory_iterator{dir, ec}) {
        if (entry.is_regular_file(ec)) {
            return true;
        }
    }
    return false;
}

std::expected<std::unique_ptr<Renderer>, core::Error> createHiprtRenderer(std::uint32_t) {
    return core::makeError(core::ErrorCode::Hip, "not implemented");
}

}  // namespace rtx::render::hiprt
