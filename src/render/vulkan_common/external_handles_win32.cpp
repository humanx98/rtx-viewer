// Windows: external memory and semaphores through opaque NT handles.

#include "render/vulkan_common/external_handles.hpp"

#include <format>

namespace rtx::render::vulkan_common {

namespace {

[[nodiscard]] std::unexpected<core::Error> interopError(std::string_view what, vk::Result why) {
    return core::makeError(core::ErrorCode::Interop,
                           std::format("{} failed: {}", what, vk::to_string(why)));
}

[[nodiscard]] HANDLE toHandle(core::NativeHandle handle) noexcept {
    return reinterpret_cast<HANDLE>(handle.value);  // NOLINT(performance-no-int-to-ptr)
}

[[nodiscard]] core::NativeHandle fromHandle(HANDLE handle) noexcept {
    return core::NativeHandle{reinterpret_cast<std::intptr_t>(handle)};
}

}  // namespace

const char* const kExternalMemoryExtension = VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME;
const char* const kExternalSemaphoreExtension = VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME;

vk::ExternalMemoryHandleTypeFlagBits toVulkan(HandleKind /*kind*/) noexcept {
    return opaqueMemoryType();
}

vk::ExternalMemoryHandleTypeFlagBits opaqueMemoryType() noexcept {
    return vk::ExternalMemoryHandleTypeFlagBits::eOpaqueWin32;
}

vk::ExternalSemaphoreHandleTypeFlagBits opaqueSemaphoreType() noexcept {
    return vk::ExternalSemaphoreHandleTypeFlagBits::eOpaqueWin32;
}

std::expected<core::NativeHandle, core::Error>
exportMemoryHandle(vk::Device device, vk::DeviceMemory memory, HandleKind kind, const Dispatch& d) {
    const auto handle =
        device.getMemoryWin32HandleKHR(vk::MemoryGetWin32HandleInfoKHR{memory, toVulkan(kind)}, d);
    if (handle.result != vk::Result::eSuccess) {
        return interopError("vkGetMemoryWin32HandleKHR", handle.result);
    }
    return fromHandle(handle.value);
}

std::expected<core::NativeHandle, core::Error>
exportSemaphoreHandle(vk::Device device, vk::Semaphore semaphore, const Dispatch& d) {
    const auto handle = device.getSemaphoreWin32HandleKHR(
        vk::SemaphoreGetWin32HandleInfoKHR{semaphore, opaqueSemaphoreType()}, d);
    if (handle.result != vk::Result::eSuccess) {
        return interopError("vkGetSemaphoreWin32HandleKHR", handle.result);
    }
    return fromHandle(handle.value);
}

std::expected<std::uint32_t, core::Error> importableMemoryTypes(vk::Device /*device*/,
                                                                core::NativeHandle /*handle*/,
                                                                HandleKind /*kind*/,
                                                                const Dispatch& /*d*/) {
    return ~std::uint32_t{0};  // Vulkan forbids the query for opaque handles
}

std::expected<vk::DeviceMemory, core::Error>
allocateImportedMemory(vk::Device device, core::NativeHandle& handle, HandleKind kind,
                       vk::MemoryAllocateInfo allocateInfo, const Dispatch& d) {
    vk::ImportMemoryWin32HandleInfoKHR importInfo{toVulkan(kind), toHandle(handle)};
    importInfo.pNext = allocateInfo.pNext;
    allocateInfo.pNext = &importInfo;
    const auto memory = device.allocateMemory(allocateInfo, nullptr, d);
    if (memory.result != vk::Result::eSuccess) {
        return interopError("vkAllocateMemory(import win32 handle)", memory.result);
    }
    core::releaseImportedHandle(handle);
    return memory.value;
}

std::expected<void, core::Error> importSemaphoreHandle(vk::Device device, vk::Semaphore semaphore,
                                                       core::NativeHandle& handle,
                                                       const Dispatch& d) {
    const vk::ImportSemaphoreWin32HandleInfoKHR importInfo{
        semaphore, {}, opaqueSemaphoreType(), toHandle(handle)};
    if (const vk::Result r = device.importSemaphoreWin32HandleKHR(importInfo, d);
        r != vk::Result::eSuccess) {
        return interopError("vkImportSemaphoreWin32HandleKHR", r);
    }
    core::releaseImportedHandle(handle);
    return {};
}

}  // namespace rtx::render::vulkan_common
