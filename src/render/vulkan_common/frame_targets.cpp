#include "render/vulkan_common/frame_targets.hpp"

namespace rtx::render::vulkan_common {

FrameTargets::~FrameTargets() {
    destroy();
}

std::expected<void, core::Error> FrameTargets::create(const Context& context) {
    ctx_ = context;
    RTX_VK_ASSIGN(
        uniforms_,
        createBuffer(
            ctx_.allocator, ctx_.device, *ctx_.dispatch,
            BufferDesc{.size = sizeof(RtFrameUniforms),
                       .usage = vk::BufferUsageFlagBits::eUniformBuffer,
                       .memoryUsage = VMA_MEMORY_USAGE_AUTO,
                       .allocationFlags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                          VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
            "rt uniform buffer"));
    RTX_VK_ASSIGN(queryPool_, unwrap(ctx_.device.createQueryPool(
                                         vk::QueryPoolCreateInfo{{}, vk::QueryType::eTimestamp, 2},
                                         nullptr, *ctx_.dispatch),
                                     "vkCreateQueryPool"));
    return {};
}

void FrameTargets::destroy() {
    if (!ctx_.device) {
        return;
    }
    output_.destroy(ctx_.allocator);
    readback_.destroy(ctx_.allocator);
    uniforms_.destroy(ctx_.allocator);
    if (queryPool_) {
        ctx_.device.destroyQueryPool(queryPool_, nullptr, *ctx_.dispatch);
        queryPool_ = vk::QueryPool{};
    }
    extent_ = {};
    ctx_ = {};
}

std::expected<void, core::Error> FrameTargets::ensureExtent(Extent2D extent) {
    if (output_ && extent_ == extent) {
        return {};
    }
    output_.destroy(ctx_.allocator);
    readback_.destroy(ctx_.allocator);

    const vk::DeviceSize bytes =
        static_cast<vk::DeviceSize>(extent.pixelCount()) * sizeof(glm::vec4);
    RTX_VK_ASSIGN(output_,
                  createBuffer(ctx_.allocator, ctx_.device, *ctx_.dispatch,
                               BufferDesc{.size = bytes,
                                          .usage = vk::BufferUsageFlagBits::eStorageBuffer |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress |
                                                   vk::BufferUsageFlagBits::eTransferSrc,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                               "rt output buffer"));
    RTX_VK_ASSIGN(
        readback_,
        createBuffer(ctx_.allocator, ctx_.device, *ctx_.dispatch,
                     BufferDesc{.size = bytes,
                                .usage = vk::BufferUsageFlagBits::eTransferDst,
                                .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                .allocationFlags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                                   VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT,
                                // The CPU reads the whole frame: cached system memory (GPU
                                // writes to it at ~2 GB/s on the dev machine; write-combined
                                // memory is far worse to read back).
                                .preferredFlags = VK_MEMORY_PROPERTY_HOST_CACHED_BIT},
                     "rt readback buffer"));
    extent_ = extent;
    return {};
}

}  // namespace rtx::render::vulkan_common
