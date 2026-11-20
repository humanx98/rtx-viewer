#pragma once

// Internal header (Vulkan types): the renderer-side import of the viewport's shared frame
// memory and timeline semaphores (feature 005, research R1/R3).

#include "core/error.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace rtx::render::vulkan_common {

class ImportedFrame {
public:
    struct Slot {
        vk::Buffer buffer;
        vk::DeviceMemory memory;
        vk::DeviceAddress address{0};
        vk::DeviceSize bytes{0};
        Extent2D extent;
    };

    ImportedFrame() = default;
    ImportedFrame(const ImportedFrame&) = delete;
    ImportedFrame& operator=(const ImportedFrame&) = delete;
    ImportedFrame(ImportedFrame&&) = delete;
    ImportedFrame& operator=(ImportedFrame&&) = delete;
    ~ImportedFrame() { destroy(); }

    // Imports every handle (memory bound to a storage/device-address buffer; timelines when
    // the fds are >= 0). Takes ownership of the fds: consumed by Vulkan on success, closed on
    // failure. On any failure everything imported so far is destroyed.
    [[nodiscard]] std::expected<void, core::Error>
    import(vk::PhysicalDevice physicalDevice, vk::Device device, const Dispatch& dispatch,
           std::span<const SharedFrameHandle> handles);
    // Caller guarantees the device is idle.
    void destroy() noexcept;

    [[nodiscard]] bool valid() const noexcept { return !slots_.empty(); }
    [[nodiscard]] const Slot& slot(std::uint32_t index) const { return slots_.at(index); }
    [[nodiscard]] std::uint32_t slotCount() const noexcept {
        return static_cast<std::uint32_t>(slots_.size());
    }
    [[nodiscard]] bool hasSemaphores() const noexcept { return static_cast<bool>(renderDone_); }
    [[nodiscard]] vk::Semaphore renderDone() const noexcept { return renderDone_; }
    [[nodiscard]] vk::Semaphore readDone() const noexcept { return readDone_; }

private:
    [[nodiscard]] std::expected<Slot, core::Error> importSlot(const SharedFrameHandle& handle);
    [[nodiscard]] std::expected<vk::Semaphore, core::Error> importSemaphore(int fd,
                                                                            const char* what);

    vk::PhysicalDevice physicalDevice_;
    vk::Device device_;
    const Dispatch* dispatch_{nullptr};
    std::vector<Slot> slots_;
    vk::Semaphore renderDone_;
    vk::Semaphore readDone_;
};

}  // namespace rtx::render::vulkan_common
