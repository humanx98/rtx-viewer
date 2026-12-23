#pragma once

// Internal header (HIP types): what differs between HIP on Linux and on Windows. Implemented by
// hip_platform_linux.cpp and hip_platform_windows.cpp; see
// specs/006-windows-support/contracts/platform-interfaces.md.

#include "core/native_handle.hpp"

#include <Orochi/Orochi.h>

#include <array>
#include <cstdint>

namespace rtx::render::hiprt {

// Null-terminated candidate lists for oroInitialize; the library found at configure time first.
[[nodiscard]] const char** hipLibraries();
[[nodiscard]] const char** hiprtcLibraries();

// Makes sure that the libraries the configured ones depend on are found. Call before
// oroInitialize.
void prepareHipLibraries();

// Import descriptors for the handles the viewport exports. The caller keeps the handle until the
// import succeeded (core::releaseImportedHandle).
[[nodiscard]] oroExternalMemoryHandleDesc externalMemoryDesc(core::NativeHandle handle,
                                                             std::uint64_t bytes);
// The types to try in order: timeline semaphore, then the opaque type some HIP versions expect.
[[nodiscard]] std::array<oroExternalSemaphoreHandleDesc, 2>
externalSemaphoreDescs(core::NativeHandle handle);

}  // namespace rtx::render::hiprt
