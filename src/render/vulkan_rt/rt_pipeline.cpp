#include "render/vulkan_rt/rt_pipeline.hpp"

#include "shaders/closest_hit_rchit_spv.hpp"
#include "shaders/miss_rmiss_spv.hpp"
#include "shaders/raygen_rgen_spv.hpp"

#include <array>
#include <cstring>
#include <vector>

namespace rtx::render::vulkan_rt {

using vulkan_common::alignUp;
using vulkan_common::BufferDesc;
using vulkan_common::createBuffer;
using vulkan_common::flushBuffer;
using vulkan_common::unwrap;

namespace {

constexpr std::uint32_t kGroupCount = 3;  // raygen, miss, hit

}  // namespace

RtPipeline::~RtPipeline() { destroy(); }

std::expected<void, core::Error> RtPipeline::create(const Context& context,
                                                    vk::Buffer uniformBuffer,
                                                    vk::DeviceSize uniformSize) {
    ctx_ = context;
    const Dispatch& d = *ctx_.dispatch;
    vk::Device device = ctx_.device;

    // The only descriptor: the uniform buffer shared by all ray tracing stages.
    const vk::DescriptorSetLayoutBinding binding{
        0, vk::DescriptorType::eUniformBuffer, 1,
        vk::ShaderStageFlagBits::eRaygenKHR | vk::ShaderStageFlagBits::eClosestHitKHR |
            vk::ShaderStageFlagBits::eMissKHR};
    RTX_VK_ASSIGN(setLayout_,
                  unwrap(device.createDescriptorSetLayout(
                             vk::DescriptorSetLayoutCreateInfo{{}, binding}, nullptr, d),
                         "vkCreateDescriptorSetLayout(rt)"));
    const vk::DescriptorPoolSize poolSize{vk::DescriptorType::eUniformBuffer, 1};
    RTX_VK_ASSIGN(descriptorPool_,
                  unwrap(device.createDescriptorPool(
                             vk::DescriptorPoolCreateInfo{{}, 1, poolSize}, nullptr, d),
                         "vkCreateDescriptorPool(rt)"));
    RTX_VK_ASSIGN(const auto sets,
                  unwrap(device.allocateDescriptorSets(
                             vk::DescriptorSetAllocateInfo{descriptorPool_, setLayout_}, d),
                         "vkAllocateDescriptorSets(rt)"));
    set_ = sets.front();
    const vk::DescriptorBufferInfo bufferInfo{uniformBuffer, 0, uniformSize};
    device.updateDescriptorSets(
        vk::WriteDescriptorSet{set_, 0, 0, vk::DescriptorType::eUniformBuffer, {}, bufferInfo}, {},
        d);

    // No push constants.
    RTX_VK_ASSIGN(layout_, unwrap(device.createPipelineLayout(
                                      vk::PipelineLayoutCreateInfo{{}, setLayout_}, nullptr, d),
                                  "vkCreatePipelineLayout(rt)"));

    RTX_VK_ASSIGN(raygenModule_,
                  unwrap(device.createShaderModule(
                             vk::ShaderModuleCreateInfo{{}, shaders::raygen_rgen_spv}, nullptr, d),
                         "vkCreateShaderModule(raygen)"));
    RTX_VK_ASSIGN(missModule_,
                  unwrap(device.createShaderModule(
                             vk::ShaderModuleCreateInfo{{}, shaders::miss_rmiss_spv}, nullptr, d),
                         "vkCreateShaderModule(miss)"));
    RTX_VK_ASSIGN(closestHitModule_,
                  unwrap(device.createShaderModule(
                             vk::ShaderModuleCreateInfo{{}, shaders::closest_hit_rchit_spv},
                             nullptr, d),
                         "vkCreateShaderModule(closest_hit)"));

    const std::array stages = {
        vk::PipelineShaderStageCreateInfo{{}, vk::ShaderStageFlagBits::eRaygenKHR, raygenModule_,
                                          "main"},
        vk::PipelineShaderStageCreateInfo{{}, vk::ShaderStageFlagBits::eMissKHR, missModule_,
                                          "main"},
        vk::PipelineShaderStageCreateInfo{{}, vk::ShaderStageFlagBits::eClosestHitKHR,
                                          closestHitModule_, "main"},
    };
    const std::array groups = {
        vk::RayTracingShaderGroupCreateInfoKHR{vk::RayTracingShaderGroupTypeKHR::eGeneral, 0,
                                               VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR,
                                               VK_SHADER_UNUSED_KHR},
        vk::RayTracingShaderGroupCreateInfoKHR{vk::RayTracingShaderGroupTypeKHR::eGeneral, 1,
                                               VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR,
                                               VK_SHADER_UNUSED_KHR},
        vk::RayTracingShaderGroupCreateInfoKHR{vk::RayTracingShaderGroupTypeKHR::eTrianglesHitGroup,
                                               VK_SHADER_UNUSED_KHR, 2, VK_SHADER_UNUSED_KHR,
                                               VK_SHADER_UNUSED_KHR},
    };
    static_assert(groups.size() == kGroupCount);

    const vk::RayTracingPipelineCreateInfoKHR info{{},      stages,  groups,  1, nullptr,
                                                   nullptr, nullptr, layout_};
    RTX_VK_ASSIGN(pipeline_,
                  unwrap(device.createRayTracingPipelineKHR(vk::DeferredOperationKHR{},
                                                            vk::PipelineCache{}, info, nullptr, d),
                         "vkCreateRayTracingPipelinesKHR"));

    return createShaderBindingTable();
}

std::expected<void, core::Error> RtPipeline::createShaderBindingTable() {
    const Dispatch& d = *ctx_.dispatch;
    const std::uint32_t handleSize = ctx_.shaderGroupHandleSize;
    const vk::DeviceSize handleStride = alignUp(handleSize, ctx_.shaderGroupHandleAlignment);
    const vk::DeviceSize baseAlign = ctx_.shaderGroupBaseAlignment;

    // One record per region, each region start aligned to shaderGroupBaseAlignment.
    const vk::DeviceSize raygenSize = alignUp(handleStride, baseAlign);
    const vk::DeviceSize missSize = alignUp(handleStride, baseAlign);
    const vk::DeviceSize hitSize = alignUp(handleStride, baseAlign);

    RTX_VK_ASSIGN(const auto handles,
                  unwrap(ctx_.device.getRayTracingShaderGroupHandlesKHR<std::uint8_t>(
                             pipeline_, 0, kGroupCount, kGroupCount * handleSize, d),
                         "vkGetRayTracingShaderGroupHandlesKHR"));

    RTX_VK_ASSIGN(sbt_,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = raygenSize + missSize + hitSize,
                                          .usage = vk::BufferUsageFlagBits::eShaderBindingTableKHR |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                          .allocationFlags =
                                              VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                              VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
                                          .alignment = baseAlign},
                               "shader binding table"));

    auto* base = static_cast<std::uint8_t*>(sbt_.mapped);
    std::memset(base, 0, sbt_.size);
    std::memcpy(base, handles.data(), handleSize);                                  // raygen
    std::memcpy(base + raygenSize, handles.data() + handleSize, handleSize);        // miss
    std::memcpy(base + raygenSize + missSize, handles.data() + 2 * handleSize, handleSize);  // hit
    RTX_VK_TRY(flushBuffer(ctx_.allocator, sbt_, "vmaFlushAllocation(sbt)"));

    raygen_ = vk::StridedDeviceAddressRegionKHR{sbt_.address, raygenSize, raygenSize};
    miss_ = vk::StridedDeviceAddressRegionKHR{sbt_.address + raygenSize, handleStride, missSize};
    hit_ = vk::StridedDeviceAddressRegionKHR{sbt_.address + raygenSize + missSize, handleStride,
                                             hitSize};
    callable_ = vk::StridedDeviceAddressRegionKHR{0, 0, 0};
    return {};
}

void RtPipeline::destroy() {
    if (!ctx_.device) {
        return;
    }
    const Dispatch& d = *ctx_.dispatch;
    vk::Device device = ctx_.device;

    sbt_.destroy(ctx_.allocator);
    if (pipeline_) {
        device.destroyPipeline(pipeline_, nullptr, d);
        pipeline_ = vk::Pipeline{};
    }
    for (vk::ShaderModule* module : {&closestHitModule_, &missModule_, &raygenModule_}) {
        if (*module) {
            device.destroyShaderModule(*module, nullptr, d);
            *module = vk::ShaderModule{};
        }
    }
    if (layout_) {
        device.destroyPipelineLayout(layout_, nullptr, d);
        layout_ = vk::PipelineLayout{};
    }
    if (descriptorPool_) {
        device.destroyDescriptorPool(descriptorPool_, nullptr, d);
        descriptorPool_ = vk::DescriptorPool{};
        set_ = vk::DescriptorSet{};
    }
    if (setLayout_) {
        device.destroyDescriptorSetLayout(setLayout_, nullptr, d);
        setLayout_ = vk::DescriptorSetLayout{};
    }
    ctx_ = {};
}

}  // namespace rtx::render::vulkan_rt
