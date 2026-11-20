#include "render/vulkan_common/imported_frame.hpp"

#include "render/vulkan_common/interop_extensions.hpp"

#include <unistd.h>

#include <format>

namespace rtx::render::vulkan_common {

namespace {

[[nodiscard]] std::unexpected<core::Error> interopError(std::string_view what,
                                                        std::string_view why) {
    return core::makeError(core::ErrorCode::Interop, std::format("{} failed: {}", what, why));
}

void closeFd(int& fd) noexcept {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

}  // namespace

std::expected<ImportedFrame::Slot, core::Error>
ImportedFrame::importSlot(const SharedFrameHandle& handle) {
    const Dispatch& d = *dispatch_;
    int fd = handle.memoryFd;
    const vk::ExternalMemoryHandleTypeFlagBits type = toVulkan(handle.kind);
    Slot slot;
    slot.bytes = handle.bytes;
    slot.extent = handle.extent;

    const vk::ExternalMemoryBufferCreateInfo external{type};
    vk::BufferCreateInfo bufferInfo{{},
                                    handle.bytes,
                                    vk::BufferUsageFlagBits::eStorageBuffer |
                                        vk::BufferUsageFlagBits::eShaderDeviceAddress |
                                        vk::BufferUsageFlagBits::eTransferSrc |
                                        vk::BufferUsageFlagBits::eTransferDst,
                                    vk::SharingMode::eExclusive};
    bufferInfo.pNext = &external;
    auto buffer = device_.createBuffer(bufferInfo, nullptr, d);
    if (buffer.result != vk::Result::eSuccess) {
        closeFd(fd);
        return interopError("vkCreateBuffer(imported frame)", vk::to_string(buffer.result));
    }
    slot.buffer = buffer.value;

    const vk::MemoryRequirements requirements = device_.getBufferMemoryRequirements(slot.buffer, d);
    std::uint32_t typeBits = requirements.memoryTypeBits;
    if (handle.kind == HandleKind::DmaBuf) {
        const auto props = device_.getMemoryFdPropertiesKHR(type, fd, d);
        if (props.result != vk::Result::eSuccess) {
            device_.destroyBuffer(slot.buffer, nullptr, d);
            closeFd(fd);
            return interopError("vkGetMemoryFdPropertiesKHR", vk::to_string(props.result));
        }
        typeBits &= props.value.memoryTypeBits;
    }
    // Same physical device as the exporter: a device-local type compatible with the buffer.
    const vk::PhysicalDeviceMemoryProperties memProps = physicalDevice_.getMemoryProperties();
    std::uint32_t typeIndex = VK_MAX_MEMORY_TYPES;
    for (std::uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
        if ((typeBits & (1U << i)) != 0 &&
            (memProps.memoryTypes[i].propertyFlags & vk::MemoryPropertyFlagBits::eDeviceLocal)) {
            typeIndex = i;
            break;
        }
    }
    if (typeIndex == VK_MAX_MEMORY_TYPES) {
        device_.destroyBuffer(slot.buffer, nullptr, d);
        closeFd(fd);
        return interopError("memory type", "no device-local type accepts the imported memory");
    }

    vk::MemoryDedicatedAllocateInfo dedicated{{}, slot.buffer};
    vk::ImportMemoryFdInfoKHR importInfo{type, fd};
    importInfo.pNext = &dedicated;
    vk::MemoryAllocateInfo allocInfo{std::max(requirements.size, vk::DeviceSize{handle.bytes}),
                                     typeIndex};
    allocInfo.pNext = &importInfo;
    auto memory = device_.allocateMemory(allocInfo, nullptr, d);
    if (memory.result != vk::Result::eSuccess) {
        device_.destroyBuffer(slot.buffer, nullptr, d);
        closeFd(fd);  // the import failed: the fd is still ours
        return interopError("vkAllocateMemory(import fd)", vk::to_string(memory.result));
    }
    slot.memory = memory.value;  // Vulkan owns the fd now
    if (const vk::Result r = device_.bindBufferMemory(slot.buffer, slot.memory, 0, d);
        r != vk::Result::eSuccess) {
        device_.freeMemory(slot.memory, nullptr, d);
        device_.destroyBuffer(slot.buffer, nullptr, d);
        return interopError("vkBindBufferMemory(imported frame)", vk::to_string(r));
    }
    slot.address = device_.getBufferAddress(vk::BufferDeviceAddressInfo{slot.buffer}, d);
    return slot;
}

std::expected<vk::Semaphore, core::Error> ImportedFrame::importSemaphore(int fd,
                                                                         const char* what) {
    const Dispatch& d = *dispatch_;
    const vk::SemaphoreTypeCreateInfo typeInfo{vk::SemaphoreType::eTimeline, 0};
    vk::SemaphoreCreateInfo info{};
    info.pNext = &typeInfo;
    auto semaphore = device_.createSemaphore(info, nullptr, d);
    if (semaphore.result != vk::Result::eSuccess) {
        closeFd(fd);
        return interopError(what, "vkCreateSemaphore: " + vk::to_string(semaphore.result));
    }
    const vk::ImportSemaphoreFdInfoKHR importInfo{
        semaphore.value, {}, vk::ExternalSemaphoreHandleTypeFlagBits::eOpaqueFd, fd};
    if (const vk::Result r = device_.importSemaphoreFdKHR(importInfo, d);
        r != vk::Result::eSuccess) {
        device_.destroySemaphore(semaphore.value, nullptr, d);
        closeFd(fd);
        return interopError(what, "vkImportSemaphoreFdKHR: " + vk::to_string(r));
    }
    return semaphore.value;  // Vulkan owns the fd now
}

std::expected<void, core::Error> ImportedFrame::import(vk::PhysicalDevice physicalDevice,
                                                       vk::Device device, const Dispatch& dispatch,
                                                       std::span<const SharedFrameHandle> handles) {
    destroy();
    physicalDevice_ = physicalDevice;
    device_ = device;
    dispatch_ = &dispatch;

    // Every fd must be consumed or closed exactly once, whatever happens.
    std::vector<SharedFrameHandle> owned{handles.begin(), handles.end()};
    const auto closeRemaining = [&](std::size_t fromSlot, bool semaphoresToo) {
        for (std::size_t i = fromSlot; i < owned.size(); ++i) {
            closeFd(owned[i].memoryFd);
        }
        if (semaphoresToo) {
            for (SharedFrameHandle& h : owned) {
                closeFd(h.renderDoneFd);
                closeFd(h.readDoneFd);
            }
        }
    };

    for (std::size_t i = 0; i < owned.size(); ++i) {
        auto slot = importSlot(owned[i]);
        owned[i].memoryFd = -1;  // consumed or closed by importSlot
        if (!slot) {
            closeRemaining(i + 1, true);
            destroy();
            return std::unexpected(slot.error());
        }
        slots_.push_back(*slot);
    }
    if (!owned.empty() && owned.front().renderDoneFd >= 0) {
        auto renderDone = importSemaphore(owned.front().renderDoneFd, "import renderDone");
        owned.front().renderDoneFd = -1;
        if (!renderDone) {
            closeRemaining(owned.size(), true);
            destroy();
            return std::unexpected(renderDone.error());
        }
        renderDone_ = *renderDone;
        auto readDone = importSemaphore(owned.front().readDoneFd, "import readDone");
        owned.front().readDoneFd = -1;
        if (!readDone) {
            closeRemaining(owned.size(), true);
            destroy();
            return std::unexpected(readDone.error());
        }
        readDone_ = *readDone;
    }
    // Only the first handle carries semaphore fds; close any duplicates defensively.
    for (std::size_t i = 1; i < owned.size(); ++i) {
        closeFd(owned[i].renderDoneFd);
        closeFd(owned[i].readDoneFd);
    }
    return {};
}

void ImportedFrame::destroy() noexcept {
    if (!device_) {
        return;
    }
    const Dispatch& d = *dispatch_;
    if (readDone_) {
        device_.destroySemaphore(readDone_, nullptr, d);
        readDone_ = vk::Semaphore{};
    }
    if (renderDone_) {
        device_.destroySemaphore(renderDone_, nullptr, d);
        renderDone_ = vk::Semaphore{};
    }
    for (Slot& slot : slots_) {
        if (slot.buffer) {
            device_.destroyBuffer(slot.buffer, nullptr, d);
        }
        if (slot.memory) {
            device_.freeMemory(slot.memory, nullptr, d);
        }
    }
    slots_.clear();
}

}  // namespace rtx::render::vulkan_common
