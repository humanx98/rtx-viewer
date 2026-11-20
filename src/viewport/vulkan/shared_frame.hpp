#pragma once

// Internal header (Vulkan types): the viewport-side shared frame of the GPU frame path —
// exportable RGBA32F slot buffers, two exportable timeline semaphores, a CPU read-back for
// self-checks and dumps (feature 005, research R1/R3).

#include "core/error.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/interop_extensions.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <vector>

namespace rtx::viewport::vulkan {

using render::vulkan_common::Buffer;
using render::vulkan_common::Dispatch;

class SharedFrameSet {
public:
    struct Context {
        vk::PhysicalDevice physicalDevice;
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        VmaAllocator allocator{nullptr};
        vk::CommandPool commandPool;
        vk::Queue queue;
        render::vulkan_common::InteropExtensions extensions;
    };

    SharedFrameSet() = default;
    SharedFrameSet(const SharedFrameSet&) = delete;
    SharedFrameSet& operator=(const SharedFrameSet&) = delete;
    SharedFrameSet(SharedFrameSet&&) = delete;
    SharedFrameSet& operator=(SharedFrameSet&&) = delete;
    ~SharedFrameSet() { destroy(); }

    // Creates `count` slot buffers of `extent` (exportable as opaque fd and, when supported,
    // dma-buf) and the two timeline semaphores (exportable when `exportSemaphores`). Destroys
    // a previous set first. Caller guarantees the device is idle.
    [[nodiscard]] std::expected<void, core::Error> create(const Context& ctx,
                                                          render::Extent2D extent,
                                                          std::uint32_t count,
                                                          bool exportSemaphores);
    void destroy() noexcept;

    // Fresh fds for one importer (memory per slot; semaphore fds on the first handle only).
    [[nodiscard]] std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    exportHandles(render::HandleKind kind) const;

    [[nodiscard]] bool valid() const noexcept { return !slots_.empty(); }
    [[nodiscard]] render::Extent2D extent() const noexcept { return extent_; }
    [[nodiscard]] std::uint32_t slotCount() const noexcept {
        return static_cast<std::uint32_t>(slots_.size());
    }
    [[nodiscard]] vk::DeviceAddress slotAddress(std::uint32_t slot) const {
        return slots_.at(slot).buffer.address;
    }
    [[nodiscard]] vk::Buffer slotBuffer(std::uint32_t slot) const { return slots_.at(slot).buffer.handle; }
    [[nodiscard]] bool hasSemaphores() const noexcept { return static_cast<bool>(renderDone_); }
    [[nodiscard]] vk::Semaphore renderDone() const noexcept { return renderDone_; }
    [[nodiscard]] vk::Semaphore readDone() const noexcept { return readDone_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

    // CPU-side timeline operations.
    [[nodiscard]] bool waitRenderDone(std::uint64_t value, std::chrono::milliseconds timeout) const;
    [[nodiscard]] std::expected<void, core::Error> signalReadDoneFromHost(std::uint64_t value) const;

    // Copies a slot into a host-cached buffer and returns the texels (waits for the GPU).
    [[nodiscard]] std::expected<std::vector<glm::vec4>, core::Error> readback(std::uint32_t slot);

private:
    struct Slot {
        Buffer buffer;
    };
    [[nodiscard]] std::expected<vk::Semaphore, core::Error> createTimeline(bool exportable);

    Context ctx_;
    vk::ExportMemoryAllocateInfo exportInfo_;  // referenced by the pool for its lifetime
    VmaPool pool_{nullptr};
    std::vector<Slot> slots_;
    render::Extent2D extent_{};
    vk::Semaphore renderDone_;
    vk::Semaphore readDone_;
    bool semaphoresExportable_{false};
    std::uint64_t generation_{0};
    Buffer readbackBuffer_;
};

}  // namespace rtx::viewport::vulkan
