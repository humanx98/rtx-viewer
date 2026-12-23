// Linux: external memory and semaphores through file descriptors.

#include "render/vulkan_common/external_handles.hpp"

#include <format>

namespace rtx::render::vulkan_common {

namespace {

[[nodiscard]] std::unexpected<core::Error> interopError(std::string_view what, vk::Result why) {
    return core::makeError(core::ErrorCode::Interop,
                           std::format("{} failed: {}", what, vk::to_string(why)));
}

[[nodiscard]] int toFd(core::NativeHandle handle) noexcept {
    return static_cast<int>(handle.value);
}

}  // namespace

const char* const kExternalMemoryExtension = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
const char* const kExternalSemaphoreExtension = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;

vk::ExternalMemoryHandleTypeFlagBits toVulkan(HandleKind kind) noexcept {
    return kind == HandleKind::DmaBuf ? vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT
                                      : opaqueMemoryType();
}

vk::ExternalMemoryHandleTypeFlagBits opaqueMemoryType() noexcept {
    return vk::ExternalMemoryHandleTypeFlagBits::eOpaqueFd;
}

vk::ExternalSemaphoreHandleTypeFlagBits opaqueSemaphoreType() noexcept {
    return vk::ExternalSemaphoreHandleTypeFlagBits::eOpaqueFd;
}

std::expected<core::NativeHandle, core::Error>
exportMemoryHandle(vk::Device device, vk::DeviceMemory memory, HandleKind kind, const Dispatch& d) {
    const auto fd = device.getMemoryFdKHR(vk::MemoryGetFdInfoKHR{memory, toVulkan(kind)}, d);
    if (fd.result != vk::Result::eSuccess) {
        return interopError("vkGetMemoryFdKHR", fd.result);
    }
    return core::NativeHandle{fd.value};
}

std::expected<core::NativeHandle, core::Error>
exportSemaphoreHandle(vk::Device device, vk::Semaphore semaphore, const Dispatch& d) {
    const auto fd =
        device.getSemaphoreFdKHR(vk::SemaphoreGetFdInfoKHR{semaphore, opaqueSemaphoreType()}, d);
    if (fd.result != vk::Result::eSuccess) {
        return interopError("vkGetSemaphoreFdKHR", fd.result);
    }
    return core::NativeHandle{fd.value};
}

std::expected<std::uint32_t, core::Error> importableMemoryTypes(vk::Device device,
                                                                core::NativeHandle handle,
                                                                HandleKind kind,
                                                                const Dispatch& d) {
    if (kind != HandleKind::DmaBuf) {
        return ~std::uint32_t{0};
    }
    const auto props = device.getMemoryFdPropertiesKHR(toVulkan(kind), toFd(handle), d);
    if (props.result != vk::Result::eSuccess) {
        return interopError("vkGetMemoryFdPropertiesKHR", props.result);
    }
    return props.value.memoryTypeBits;
}

std::expected<vk::DeviceMemory, core::Error>
allocateImportedMemory(vk::Device device, core::NativeHandle& handle, HandleKind kind,
                       vk::MemoryAllocateInfo allocateInfo, const Dispatch& d) {
    vk::ImportMemoryFdInfoKHR importInfo{toVulkan(kind), toFd(handle)};
    importInfo.pNext = allocateInfo.pNext;
    allocateInfo.pNext = &importInfo;
    const auto memory = device.allocateMemory(allocateInfo, nullptr, d);
    if (memory.result != vk::Result::eSuccess) {
        return interopError("vkAllocateMemory(import fd)", memory.result);
    }
    core::releaseImportedHandle(handle);
    return memory.value;
}

std::expected<void, core::Error> importSemaphoreHandle(vk::Device device, vk::Semaphore semaphore,
                                                       core::NativeHandle& handle,
                                                       const Dispatch& d) {
    const vk::ImportSemaphoreFdInfoKHR importInfo{
        semaphore, {}, opaqueSemaphoreType(), toFd(handle)};
    if (const vk::Result r = device.importSemaphoreFdKHR(importInfo, d);
        r != vk::Result::eSuccess) {
        return interopError("vkImportSemaphoreFdKHR", r);
    }
    core::releaseImportedHandle(handle);
    return {};
}

}  // namespace rtx::render::vulkan_common
