#pragma once

#include "core/error.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <expected>

namespace rtx::render::vulkan_rq {

using vulkan_common::Dispatch;

// Compute pipeline of the ray query backend and its single-binding descriptor set (the shared
// RtFrameUniforms buffer; no push constants).
class RqPipeline {
public:
    struct Context {
        vk::PhysicalDevice physicalDevice;
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        VmaAllocator allocator{nullptr};
    };

    RqPipeline() = default;
    RqPipeline(const RqPipeline&) = delete;
    RqPipeline& operator=(const RqPipeline&) = delete;
    RqPipeline(RqPipeline&&) = delete;
    RqPipeline& operator=(RqPipeline&&) = delete;
    ~RqPipeline();

    [[nodiscard]] std::expected<void, core::Error>
    create(const Context& context, vk::Buffer uniformBuffer, vk::DeviceSize uniformSize);
    void destroy();

    [[nodiscard]] vk::Pipeline pipeline() const noexcept { return pipeline_; }
    [[nodiscard]] vk::PipelineLayout layout() const noexcept { return layout_; }
    [[nodiscard]] vk::DescriptorSet descriptorSet() const noexcept { return set_; }

private:
    Context ctx_;
    vk::DescriptorSetLayout setLayout_;
    vk::DescriptorPool descriptorPool_;
    vk::DescriptorSet set_;
    vk::PipelineLayout layout_;
    vk::ShaderModule module_;
    vk::Pipeline pipeline_;
};

}  // namespace rtx::render::vulkan_rq
