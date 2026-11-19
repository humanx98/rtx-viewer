#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/renderer.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <vector>

// Public header of the HIPRT backend: no HIP / HIPRT / Orochi types (constitution, Principle
// II). See specs/004-hiprt-backend/contracts/hiprt-backend.md.

namespace rtx::render::hiprt {

// Requirements from the registry (required = DeviceCapabilities::Hip, discrete only).
[[nodiscard]] BackendRequirements requirements();

// Every device HIP reports, in HIP ordinal order (DeviceInfo::id = ordinal). Loads the HIP
// runtime once per process from the directory fixed at build time. Errors:
// Error{NoCapableDevice, "HIP runtime not found"} / "No HIP devices".
[[nodiscard]] std::expected<std::vector<DeviceInfo>, core::Error> enumerateHipDevices();

// Directory HIPRT caches compiled kernels in: <directory of the executable>/hiprt_cache.
[[nodiscard]] std::filesystem::path kernelCacheDirectory();

// True when kernelCacheDirectory() exists and holds at least one file (best effort; drives the
// "Compiling HIPRT kernels…" overlay text).
[[nodiscard]] bool kernelCacheWarm();

// Creates the renderer on HIP device `deviceId` (must be selectable for requirements()). Blocks
// while the trace kernel compiles on a cold cache (tens of seconds). Errors: NoCapableDevice
// for a bad id, Hip for HIP / HIPRT failures ("<call> failed: <reason>").
[[nodiscard]] std::expected<std::unique_ptr<Renderer>, core::Error>
createHiprtRenderer(std::uint32_t deviceId);

}  // namespace rtx::render::hiprt
