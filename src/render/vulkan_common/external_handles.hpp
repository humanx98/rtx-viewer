#pragma once

// Internal header (Vulkan types): external memory and semaphores through the handles of the
// platform. Implemented by external_handles_fd.cpp (Linux) and external_handles_win32.cpp
// (Windows); see specs/006-windows-support/contracts/platform-interfaces.md.

#include "core/error.hpp"
#include "core/native_handle.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <cstdint>
#include <expected>

namespace rtx::render::vulkan_common {

// Device extensions that export and import memory and semaphores on this platform.
extern const char* const kExternalMemoryExtension;
extern const char* const kExternalSemaphoreExtension;

[[nodiscard]] vk::ExternalMemoryHandleTypeFlagBits toVulkan(HandleKind kind) noexcept;
// The kind every device with kExternalMemoryExtension supports.
[[nodiscard]] vk::ExternalMemoryHandleTypeFlagBits opaqueMemoryType() noexcept;
[[nodiscard]] vk::ExternalSemaphoreHandleTypeFlagBits opaqueSemaphoreType() noexcept;

// A new handle owned by the caller. Error{Interop, "<Vulkan function> failed: <reason>"}.
[[nodiscard]] std::expected<core::NativeHandle, core::Error>
exportMemoryHandle(vk::Device device, vk::DeviceMemory memory, HandleKind kind, const Dispatch& d);
[[nodiscard]] std::expected<core::NativeHandle, core::Error>
exportSemaphoreHandle(vk::Device device, vk::Semaphore semaphore, const Dispatch& d);

// Memory type bits the handle can be imported to; all bits for the opaque kinds, whose memory
// types are those of the exporter.
[[nodiscard]] std::expected<std::uint32_t, core::Error>
importableMemoryTypes(vk::Device device, core::NativeHandle handle, HandleKind kind,
                      const Dispatch& d);

// Both imports consume the handle on success and leave it to the caller on failure.
// `allocateInfo` may carry its own pNext chain; the import info is put in front of it.
[[nodiscard]] std::expected<vk::DeviceMemory, core::Error>
allocateImportedMemory(vk::Device device, core::NativeHandle& handle, HandleKind kind,
                       vk::MemoryAllocateInfo allocateInfo, const Dispatch& d);
[[nodiscard]] std::expected<void, core::Error> importSemaphoreHandle(vk::Device device,
                                                                     vk::Semaphore semaphore,
                                                                     core::NativeHandle& handle,
                                                                     const Dispatch& d);

}  // namespace rtx::render::vulkan_common
