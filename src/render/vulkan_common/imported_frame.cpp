#include "render/vulkan_common/imported_frame.hpp"

#include "render/vulkan_common/external_handles.hpp"

#include <format>

namespace rtx::render::vulkan_common {

namespace {

[[nodiscard]] std::unexpected<core::Error> interopError(std::string_view what,
                                                        std::string_view why) {
    return core::makeError(core::ErrorCode::Interop, std::format("{} failed: {}", what, why));
}

}  // namespace

std::expected<ImportedFrame::Slot, core::Error>
ImportedFrame::importSlot(SharedFrameHandle& handle) {
    const Dispatch& d = *dispatch_;
    Slot slot;
    slot.bytes = handle.bytes;
    slot.extent = handle.extent;

    const vk::ExternalMemoryBufferCreateInfo external{toVulkan(handle.kind)};
    vk::BufferCreateInfo bufferInfo{
        {},
        handle.bytes,
        vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress |
            vk::BufferUsageFlagBits::eTransferSrc | vk::BufferUsageFlagBits::eTransferDst,
        vk::SharingMode::eExclusive};
    bufferInfo.pNext = &external;
    auto buffer = device_.createBuffer(bufferInfo, nullptr, d);
    if (buffer.result != vk::Result::eSuccess) {
        return interopError("vkCreateBuffer(imported frame)", vk::to_string(buffer.result));
    }
    slot.buffer = buffer.value;

    const vk::MemoryRequirements requirements = device_.getBufferMemoryRequirements(slot.buffer, d);
    std::uint32_t typeBits = requirements.memoryTypeBits;
    const auto importable = importableMemoryTypes(device_, handle.memory, handle.kind, d);
    if (!importable) {
        device_.destroyBuffer(slot.buffer, nullptr, d);
        return std::unexpected(importable.error());
    }
    typeBits &= *importable;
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
        return interopError("memory type", "no device-local type accepts the imported memory");
    }

    vk::MemoryDedicatedAllocateInfo dedicated{{}, slot.buffer};
    vk::MemoryAllocateFlagsInfo flagsInfo{vk::MemoryAllocateFlagBits::eDeviceAddress};
    flagsInfo.pNext = &dedicated;
    vk::MemoryAllocateInfo allocInfo{std::max(requirements.size, vk::DeviceSize{handle.bytes}),
                                     typeIndex};
    allocInfo.pNext = &flagsInfo;
    const auto memory = allocateImportedMemory(device_, handle.memory, handle.kind, allocInfo, d);
    if (!memory) {
        device_.destroyBuffer(slot.buffer, nullptr, d);
        return std::unexpected(memory.error());
    }
    slot.memory = *memory;
    if (const vk::Result r = device_.bindBufferMemory(slot.buffer, slot.memory, 0, d);
        r != vk::Result::eSuccess) {
        device_.freeMemory(slot.memory, nullptr, d);
        device_.destroyBuffer(slot.buffer, nullptr, d);
        return interopError("vkBindBufferMemory(imported frame)", vk::to_string(r));
    }
    slot.address = device_.getBufferAddress(vk::BufferDeviceAddressInfo{slot.buffer}, d);
    return slot;
}

std::expected<vk::Semaphore, core::Error> ImportedFrame::importSemaphore(core::NativeHandle& handle,
                                                                         const char* what) {
    const Dispatch& d = *dispatch_;
    const vk::SemaphoreTypeCreateInfo typeInfo{vk::SemaphoreType::eTimeline, 0};
    vk::SemaphoreCreateInfo info{};
    info.pNext = &typeInfo;
    auto semaphore = device_.createSemaphore(info, nullptr, d);
    if (semaphore.result != vk::Result::eSuccess) {
        return interopError(what, "vkCreateSemaphore: " + vk::to_string(semaphore.result));
    }
    if (const auto imported = importSemaphoreHandle(device_, semaphore.value, handle, d);
        !imported) {
        device_.destroySemaphore(semaphore.value, nullptr, d);
        return interopError(what, imported.error().message);
    }
    return semaphore.value;
}

std::expected<void, core::Error> ImportedFrame::import(vk::PhysicalDevice physicalDevice,
                                                       vk::Device device, const Dispatch& dispatch,
                                                       std::span<const SharedFrameHandle> handles) {
    destroy();
    physicalDevice_ = physicalDevice;
    device_ = device;
    dispatch_ = &dispatch;

    // Every handle must be consumed or closed exactly once, whatever happens. A successful
    // import resets the handle, so closing all of them closes what is left.
    std::vector<SharedFrameHandle> owned{handles.begin(), handles.end()};
    const auto closeRemaining = [&] {
        for (SharedFrameHandle& h : owned) {
            core::closeNativeHandle(h.memory);
            core::closeNativeHandle(h.renderDone);
            core::closeNativeHandle(h.readDone);
        }
    };

    for (SharedFrameHandle& h : owned) {
        auto slot = importSlot(h);
        if (!slot) {
            closeRemaining();
            destroy();
            return std::unexpected(slot.error());
        }
        slots_.push_back(*slot);
    }
    if (!owned.empty() && owned.front().renderDone.valid()) {
        auto renderDone = importSemaphore(owned.front().renderDone, "import renderDone");
        if (!renderDone) {
            closeRemaining();
            destroy();
            return std::unexpected(renderDone.error());
        }
        renderDone_ = *renderDone;
        auto readDone = importSemaphore(owned.front().readDone, "import readDone");
        if (!readDone) {
            closeRemaining();
            destroy();
            return std::unexpected(readDone.error());
        }
        readDone_ = *readDone;
    }
    closeRemaining();  // only the first slot carries semaphores; close any duplicates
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
    device_ = vk::Device{};  // the device may be destroyed before this object
    dispatch_ = nullptr;
}

}  // namespace rtx::render::vulkan_common
