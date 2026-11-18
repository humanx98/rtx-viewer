#include "render/vulkan_rq/rq_pipeline.hpp"

#include "shaders/normals_comp_spv.hpp"

namespace rtx::render::vulkan_rq {

using vulkan_common::unwrap;

RqPipeline::~RqPipeline() {
    destroy();
}

std::expected<void, core::Error>
RqPipeline::create(const Context& context, vk::Buffer uniformBuffer, vk::DeviceSize uniformSize) {
    ctx_ = context;
    const Dispatch& d = *ctx_.dispatch;
    vk::Device device = ctx_.device;

    // The only descriptor: the uniform buffer shared with every Vulkan backend.
    const vk::DescriptorSetLayoutBinding binding{0, vk::DescriptorType::eUniformBuffer, 1,
                                                 vk::ShaderStageFlagBits::eCompute};
    RTX_VK_ASSIGN(setLayout_,
                  unwrap(device.createDescriptorSetLayout(
                             vk::DescriptorSetLayoutCreateInfo{{}, binding}, nullptr, d),
                         "vkCreateDescriptorSetLayout(rq)"));
    const vk::DescriptorPoolSize poolSize{vk::DescriptorType::eUniformBuffer, 1};
    RTX_VK_ASSIGN(descriptorPool_,
                  unwrap(device.createDescriptorPool(vk::DescriptorPoolCreateInfo{{}, 1, poolSize},
                                                     nullptr, d),
                         "vkCreateDescriptorPool(rq)"));
    RTX_VK_ASSIGN(const auto sets,
                  unwrap(device.allocateDescriptorSets(
                             vk::DescriptorSetAllocateInfo{descriptorPool_, setLayout_}, d),
                         "vkAllocateDescriptorSets(rq)"));
    set_ = sets.front();
    const vk::DescriptorBufferInfo bufferInfo{uniformBuffer, 0, uniformSize};
    device.updateDescriptorSets(
        vk::WriteDescriptorSet{set_, 0, 0, vk::DescriptorType::eUniformBuffer, {}, bufferInfo}, {},
        d);

    // No push constants.
    RTX_VK_ASSIGN(layout_, unwrap(device.createPipelineLayout(
                                      vk::PipelineLayoutCreateInfo{{}, setLayout_}, nullptr, d),
                                  "vkCreatePipelineLayout(rq)"));
    RTX_VK_ASSIGN(module_,
                  unwrap(device.createShaderModule(
                             vk::ShaderModuleCreateInfo{{}, shaders::normals_comp_spv}, nullptr, d),
                         "vkCreateShaderModule(normals.comp)"));

    const vk::PipelineShaderStageCreateInfo stage{
        {}, vk::ShaderStageFlagBits::eCompute, module_, "main"};
    const vk::ComputePipelineCreateInfo info{{}, stage, layout_};
    RTX_VK_ASSIGN(pipeline_,
                  unwrap(device.createComputePipeline(vk::PipelineCache{}, info, nullptr, d),
                         "vkCreateComputePipelines(normals)"));
    return {};
}

void RqPipeline::destroy() {
    if (!ctx_.device) {
        return;
    }
    const Dispatch& d = *ctx_.dispatch;
    vk::Device device = ctx_.device;
    if (pipeline_) {
        device.destroyPipeline(pipeline_, nullptr, d);
        pipeline_ = vk::Pipeline{};
    }
    if (module_) {
        device.destroyShaderModule(module_, nullptr, d);
        module_ = vk::ShaderModule{};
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

}  // namespace rtx::render::vulkan_rq
