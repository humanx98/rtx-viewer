#pragma once

#include "core/error.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <cstdint>
#include <expected>

namespace rtx::render::vulkan_rt {

using vulkan_common::Buffer;
using vulkan_common::Dispatch;

// Ray tracing pipeline (raygen, miss, one triangle hit group), its single-binding descriptor
// set (the shared RtFrameUniforms buffer; no push constants), and the shader binding table.
class RtPipeline {
public:
    struct Context {
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        VmaAllocator allocator{nullptr};
        std::uint32_t shaderGroupHandleSize{0};
        std::uint32_t shaderGroupHandleAlignment{0};
        std::uint32_t shaderGroupBaseAlignment{0};
    };

    RtPipeline() = default;
    RtPipeline(const RtPipeline&) = delete;
    RtPipeline& operator=(const RtPipeline&) = delete;
    RtPipeline(RtPipeline&&) = delete;
    RtPipeline& operator=(RtPipeline&&) = delete;
    ~RtPipeline();

    [[nodiscard]] std::expected<void, core::Error> create(const Context& context,
                                                          vk::Buffer uniformBuffer,
                                                          vk::DeviceSize uniformSize);
    void destroy();

    [[nodiscard]] vk::Pipeline pipeline() const noexcept { return pipeline_; }
    [[nodiscard]] vk::PipelineLayout layout() const noexcept { return layout_; }
    [[nodiscard]] vk::DescriptorSet descriptorSet() const noexcept { return set_; }
    [[nodiscard]] const vk::StridedDeviceAddressRegionKHR& raygenRegion() const noexcept {
        return raygen_;
    }
    [[nodiscard]] const vk::StridedDeviceAddressRegionKHR& missRegion() const noexcept {
        return miss_;
    }
    [[nodiscard]] const vk::StridedDeviceAddressRegionKHR& hitRegion() const noexcept {
        return hit_;
    }
    [[nodiscard]] const vk::StridedDeviceAddressRegionKHR& callableRegion() const noexcept {
        return callable_;
    }

private:
    [[nodiscard]] std::expected<void, core::Error> createShaderBindingTable();

    Context ctx_;
    vk::DescriptorSetLayout setLayout_;
    vk::DescriptorPool descriptorPool_;
    vk::DescriptorSet set_;
    vk::PipelineLayout layout_;
    vk::ShaderModule raygenModule_;
    vk::ShaderModule missModule_;
    vk::ShaderModule closestHitModule_;
    vk::Pipeline pipeline_;
    Buffer sbt_;
    vk::StridedDeviceAddressRegionKHR raygen_{};
    vk::StridedDeviceAddressRegionKHR miss_{};
    vk::StridedDeviceAddressRegionKHR hit_{};
    vk::StridedDeviceAddressRegionKHR callable_{};
};

}  // namespace rtx::render::vulkan_rt
