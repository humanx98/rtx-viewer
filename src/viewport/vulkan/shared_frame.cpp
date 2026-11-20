#include "viewport/vulkan/shared_frame.hpp"

#include <unistd.h>

#include <cstring>
#include <format>
#include <utility>

namespace rtx::viewport::vulkan {

using render::vulkan_common::check;
using render::vulkan_common::toVulkan;
using render::vulkan_common::unwrap;

namespace {

[[nodiscard]] std::unexpected<core::Error> interopError(std::string_view what,
                                                        std::string_view why) {
    return core::makeError(core::ErrorCode::Interop, std::format("{} failed: {}", what, why));
}

}  // namespace

std::expected<vk::Semaphore, core::Error> SharedFrameSet::createTimeline(bool exportable) {
    const Dispatch& d = *ctx_.dispatch;
    const vk::ExportSemaphoreCreateInfo exportInfo{
        vk::ExternalSemaphoreHandleTypeFlagBits::eOpaqueFd};
    vk::SemaphoreTypeCreateInfo typeInfo{vk::SemaphoreType::eTimeline, 0};
    if (exportable) {
        typeInfo.pNext = &exportInfo;
    }
    vk::SemaphoreCreateInfo info{};
    info.pNext = &typeInfo;
    RTX_VK_ASSIGN(const vk::Semaphore semaphore,
                  unwrap(ctx_.device.createSemaphore(info, nullptr, d),
                         "vkCreateSemaphore(timeline)"));
    return semaphore;
}

std::expected<void, core::Error> SharedFrameSet::create(const Context& ctx, render::Extent2D extent,
                                                        std::uint32_t count, bool exportSemaphores) {
    destroy();
    ctx_ = ctx;
    const Dispatch& d = *ctx_.dispatch;
    if (!ctx_.extensions.exportMemory()) {
        return interopError("shared frame", "VK_KHR_external_memory_fd not available");
    }
    if (exportSemaphores && !ctx_.extensions.exportSemaphores()) {
        return interopError("shared frame", "VK_KHR_external_semaphore_fd not available");
    }
    ++generation_;

    const vk::ExternalMemoryHandleTypeFlags handleTypes =
        vk::ExternalMemoryHandleTypeFlagBits::eOpaqueFd |
        (ctx_.extensions.dmaBuf ? vk::ExternalMemoryHandleTypeFlags{
                                      vk::ExternalMemoryHandleTypeFlagBits::eDmaBufEXT}
                                : vk::ExternalMemoryHandleTypeFlags{});
    const vk::DeviceSize bytes =
        static_cast<vk::DeviceSize>(extent.pixelCount()) * sizeof(glm::vec4);
    const vk::ExternalMemoryBufferCreateInfo externalBuffer{handleTypes};
    vk::BufferCreateInfo bufferInfo{{},
                                    bytes,
                                    vk::BufferUsageFlagBits::eStorageBuffer |
                                        vk::BufferUsageFlagBits::eShaderDeviceAddress |
                                        vk::BufferUsageFlagBits::eTransferSrc |
                                        vk::BufferUsageFlagBits::eTransferDst,
                                    vk::SharingMode::eExclusive};
    bufferInfo.pNext = &externalBuffer;
    const auto cBufferInfo = static_cast<VkBufferCreateInfo>(bufferInfo);

    // One VMA pool whose allocations carry the export info; dedicated allocations so that
    // every slot is its own VkDeviceMemory at offset 0 (what the importers need).
    VmaAllocationCreateInfo sample{};
    sample.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    std::uint32_t memoryTypeIndex = 0;
    RTX_VK_TRY(check(vmaFindMemoryTypeIndexForBufferInfo(ctx_.allocator, &cBufferInfo, &sample,
                                                         &memoryTypeIndex),
                     "vmaFindMemoryTypeIndexForBufferInfo(shared frame)"));
    exportInfo_ = vk::ExportMemoryAllocateInfo{handleTypes};
    VmaPoolCreateInfo poolInfo{};
    poolInfo.memoryTypeIndex = memoryTypeIndex;
    poolInfo.pMemoryAllocateNext = &exportInfo_;
    RTX_VK_TRY(check(vmaCreatePool(ctx_.allocator, &poolInfo, &pool_), "vmaCreatePool(shared frame)"));

    for (std::uint32_t i = 0; i < count; ++i) {
        VmaAllocationCreateInfo allocInfo{};
        allocInfo.pool = pool_;
        allocInfo.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
        Slot slot;
        VkBuffer raw = VK_NULL_HANDLE;
        VmaAllocationInfo info{};
        RTX_VK_TRY(check(vmaCreateBuffer(ctx_.allocator, &cBufferInfo, &allocInfo, &raw,
                                         &slot.buffer.allocation, &info),
                         "vmaCreateBuffer(shared frame)"));
        slot.buffer.handle = vk::Buffer{raw};
        slot.buffer.size = bytes;
        slot.buffer.address =
            ctx_.device.getBufferAddress(vk::BufferDeviceAddressInfo{slot.buffer.handle}, d);
        slots_.push_back(std::move(slot));
    }
    extent_ = extent;

    RTX_VK_ASSIGN(renderDone_, createTimeline(exportSemaphores));
    RTX_VK_ASSIGN(readDone_, createTimeline(exportSemaphores));
    semaphoresExportable_ = exportSemaphores;
    return {};
}

void SharedFrameSet::destroy() noexcept {
    if (!ctx_.device) {
        return;
    }
    const Dispatch& d = *ctx_.dispatch;
    (void)ctx_.device.waitIdle(d);
    readbackBuffer_.destroy(ctx_.allocator);
    if (readDone_) {
        ctx_.device.destroySemaphore(readDone_, nullptr, d);
        readDone_ = vk::Semaphore{};
    }
    if (renderDone_) {
        ctx_.device.destroySemaphore(renderDone_, nullptr, d);
        renderDone_ = vk::Semaphore{};
    }
    for (Slot& slot : slots_) {
        slot.buffer.destroy(ctx_.allocator);
    }
    slots_.clear();
    if (pool_ != nullptr) {
        vmaDestroyPool(ctx_.allocator, pool_);
        pool_ = nullptr;
    }
    extent_ = {};
}

std::expected<std::vector<render::SharedFrameHandle>, core::Error>
SharedFrameSet::exportHandles(render::HandleKind kind) const {
    const Dispatch& d = *ctx_.dispatch;
    if (kind == render::HandleKind::DmaBuf && !ctx_.extensions.dmaBuf) {
        return interopError("export", "VK_EXT_external_memory_dma_buf not available");
    }
    std::vector<render::SharedFrameHandle> handles;
    const auto closeAll = [&] {
        for (render::SharedFrameHandle& h : handles) {
            for (int* fd : {&h.memoryFd, &h.renderDoneFd, &h.readDoneFd}) {
                if (*fd >= 0) {
                    ::close(*fd);
                    *fd = -1;
                }
            }
        }
    };
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        VmaAllocationInfo info{};
        vmaGetAllocationInfo(ctx_.allocator, slots_[i].buffer.allocation, &info);
        const auto fd = ctx_.device.getMemoryFdKHR(
            vk::MemoryGetFdInfoKHR{vk::DeviceMemory{info.deviceMemory}, toVulkan(kind)}, d);
        if (fd.result != vk::Result::eSuccess) {
            closeAll();
            return interopError("vkGetMemoryFdKHR", vk::to_string(fd.result));
        }
        handles.push_back(render::SharedFrameHandle{.memoryFd = fd.value,
                                                    .kind = kind,
                                                    .bytes = slots_[i].buffer.size,
                                                    .extent = extent_,
                                                    .slot = i,
                                                    .renderDoneFd = -1,
                                                    .readDoneFd = -1});
    }
    if (semaphoresExportable_ && !handles.empty()) {
        for (auto [semaphore, target] :
             {std::pair{renderDone_, &handles.front().renderDoneFd},
              std::pair{readDone_, &handles.front().readDoneFd}}) {
            const auto fd = ctx_.device.getSemaphoreFdKHR(
                vk::SemaphoreGetFdInfoKHR{semaphore,
                                          vk::ExternalSemaphoreHandleTypeFlagBits::eOpaqueFd},
                d);
            if (fd.result != vk::Result::eSuccess) {
                closeAll();
                return interopError("vkGetSemaphoreFdKHR", vk::to_string(fd.result));
            }
            *target = fd.value;
        }
    }
    return handles;
}

bool SharedFrameSet::waitRenderDone(std::uint64_t value, std::chrono::milliseconds timeout) const {
    if (!renderDone_) {
        return false;
    }
    const vk::SemaphoreWaitInfo waitInfo{{}, renderDone_, value};
    const auto nanos = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(timeout).count());
    return ctx_.device.waitSemaphores(waitInfo, nanos, *ctx_.dispatch) == vk::Result::eSuccess;
}

std::expected<void, core::Error> SharedFrameSet::signalReadDoneFromHost(std::uint64_t value) const {
    if (!readDone_) {
        return {};
    }
    RTX_VK_TRY(check(ctx_.device.signalSemaphore(vk::SemaphoreSignalInfo{readDone_, value},
                                                 *ctx_.dispatch),
                     "vkSignalSemaphore(readDone)"));
    return {};
}

std::expected<std::vector<glm::vec4>, core::Error> SharedFrameSet::readback(std::uint32_t slot) {
    const Dispatch& d = *ctx_.dispatch;
    if (slot >= slots_.size()) {
        return interopError("readback", "no such slot");
    }
    const vk::DeviceSize bytes = slots_[slot].buffer.size;
    if (!readbackBuffer_ || readbackBuffer_.size < bytes) {
        readbackBuffer_.destroy(ctx_.allocator);
        RTX_VK_ASSIGN(readbackBuffer_,
                      render::vulkan_common::createBuffer(
                          ctx_.allocator, ctx_.device, d,
                          render::vulkan_common::BufferDesc{
                              .size = bytes,
                              .usage = vk::BufferUsageFlagBits::eTransferDst,
                              .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                              .allocationFlags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                                 VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT,
                              .alignment = 0,
                              .preferredFlags = VK_MEMORY_PROPERTY_HOST_CACHED_BIT},
                          "shared frame readback"));
    }
    RTX_VK_ASSIGN(const auto buffers,
                  unwrap(ctx_.device.allocateCommandBuffers(
                             vk::CommandBufferAllocateInfo{ctx_.commandPool,
                                                           vk::CommandBufferLevel::ePrimary, 1},
                             d),
                         "vkAllocateCommandBuffers(readback)"));
    const vk::CommandBuffer cmd = buffers.front();
    const auto freeCmd = [&] { ctx_.device.freeCommandBuffers(ctx_.commandPool, cmd, d); };
    RTX_VK_TRY(check(
        cmd.begin(vk::CommandBufferBeginInfo{vk::CommandBufferUsageFlagBits::eOneTimeSubmit}, d),
        "vkBeginCommandBuffer(readback)"));
    const vk::BufferMemoryBarrier2 before{vk::PipelineStageFlagBits2::eAllCommands,
                                          vk::AccessFlagBits2::eMemoryWrite,
                                          vk::PipelineStageFlagBits2::eCopy,
                                          vk::AccessFlagBits2::eTransferRead,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          slots_[slot].buffer.handle,
                                          0,
                                          VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, before, {}}, d);
    cmd.copyBuffer(slots_[slot].buffer.handle, readbackBuffer_.handle, vk::BufferCopy{0, 0, bytes}, d);
    const vk::BufferMemoryBarrier2 after{vk::PipelineStageFlagBits2::eCopy,
                                         vk::AccessFlagBits2::eTransferWrite,
                                         vk::PipelineStageFlagBits2::eHost,
                                         vk::AccessFlagBits2::eHostRead,
                                         VK_QUEUE_FAMILY_IGNORED,
                                         VK_QUEUE_FAMILY_IGNORED,
                                         readbackBuffer_.handle,
                                         0,
                                         VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, after, {}}, d);
    RTX_VK_TRY(check(cmd.end(d), "vkEndCommandBuffer(readback)"));

    RTX_VK_ASSIGN(const vk::Fence fence,
                  unwrap(ctx_.device.createFence(vk::FenceCreateInfo{}, nullptr, d), "vkCreateFence"));
    const vk::CommandBufferSubmitInfo cmdInfo{cmd};
    const vk::SubmitInfo2 submit{{}, {}, cmdInfo, {}};
    auto result = check(ctx_.queue.submit2(submit, fence, d), "vkQueueSubmit2(readback)");
    if (result) {
        result = check(ctx_.device.waitForFences(fence, VK_TRUE, UINT64_MAX, d),
                       "vkWaitForFences(readback)");
    }
    ctx_.device.destroyFence(fence, nullptr, d);
    freeCmd();
    if (!result) {
        return std::unexpected(result.error());
    }
    RTX_VK_TRY(render::vulkan_common::invalidateBuffer(ctx_.allocator, readbackBuffer_,
                                                       "vmaInvalidateAllocation(readback)"));
    std::vector<glm::vec4> texels(extent_.pixelCount());
    std::memcpy(texels.data(), readbackBuffer_.mapped, bytes);
    return texels;
}

}  // namespace rtx::viewport::vulkan
