#include "viewport/vulkan/frame_presenter.hpp"

#include "shaders/present_frame_frag_spv.hpp"
#include "shaders/present_frame_vert_spv.hpp"
#include "viewport/vulkan/swapchain.hpp"

#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace rtx::viewport::vulkan {

using render::vulkan_common::BufferDesc;
using render::vulkan_common::check;
using render::vulkan_common::createBuffer;
using render::vulkan_common::flushBuffer;
using render::vulkan_common::unwrap;

FramePresenter::~FramePresenter() {
    destroy();
}

std::expected<void, core::Error> FramePresenter::create(const Context& context,
                                                        vk::Format swapchainFormat) {
    ctx_ = context;
    const Dispatch& d = *ctx_.dispatch;
    vk::Device device = ctx_.device;

    // Descriptor set layout: one uniform buffer (fragment stage) - the only descriptor.
    const vk::DescriptorSetLayoutBinding binding{0, vk::DescriptorType::eUniformBuffer, 1,
                                                 vk::ShaderStageFlagBits::eFragment};
    RTX_VK_ASSIGN(setLayout_,
                  unwrap(device.createDescriptorSetLayout(
                             vk::DescriptorSetLayoutCreateInfo{{}, binding}, nullptr, d),
                         "vkCreateDescriptorSetLayout"));

    const vk::DescriptorPoolSize poolSize{vk::DescriptorType::eUniformBuffer, ctx_.framesInFlight};
    RTX_VK_ASSIGN(
        descriptorPool_,
        unwrap(device.createDescriptorPool(
                   vk::DescriptorPoolCreateInfo{{}, ctx_.framesInFlight, poolSize}, nullptr, d),
               "vkCreateDescriptorPool"));

    RTX_VK_ASSIGN(pipelineLayout_,
                  unwrap(device.createPipelineLayout(vk::PipelineLayoutCreateInfo{{}, setLayout_},
                                                     nullptr, d),
                         "vkCreatePipelineLayout"));

    RTX_VK_ASSIGN(
        vertModule_,
        unwrap(device.createShaderModule(
                   vk::ShaderModuleCreateInfo{{}, shaders::present_frame_vert_spv}, nullptr, d),
               "vkCreateShaderModule(present_frame.vert)"));
    RTX_VK_ASSIGN(
        fragModule_,
        unwrap(device.createShaderModule(
                   vk::ShaderModuleCreateInfo{{}, shaders::present_frame_frag_spv}, nullptr, d),
               "vkCreateShaderModule(present_frame.frag)"));

    RTX_VK_TRY(createPipeline(swapchainFormat));

    // Per frame in flight: staging buffer (grown on demand), uniform buffer, descriptor set.
    std::vector<vk::DescriptorSetLayout> layouts(ctx_.framesInFlight, setLayout_);
    RTX_VK_ASSIGN(const auto sets,
                  unwrap(device.allocateDescriptorSets(
                             vk::DescriptorSetAllocateInfo{descriptorPool_, layouts}, d),
                         "vkAllocateDescriptorSets"));
    slots_.resize(ctx_.framesInFlight);
    for (std::uint32_t i = 0; i < ctx_.framesInFlight; ++i) {
        Slot& slot = slots_[i];
        slot.set = sets[i];
        RTX_VK_ASSIGN(
            slot.uniforms,
            createBuffer(ctx_.allocator, device, d,
                         BufferDesc{.size = sizeof(ViewportUniforms),
                                    .usage = vk::BufferUsageFlagBits::eUniformBuffer,
                                    .memoryUsage = VMA_MEMORY_USAGE_AUTO,
                                    .allocationFlags =
                                        VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
                         "viewport uniform buffer"));
        const vk::DescriptorBufferInfo bufferInfo{slot.uniforms.handle, 0,
                                                  sizeof(ViewportUniforms)};
        const vk::WriteDescriptorSet write{slot.set,  0, 0, vk::DescriptorType::eUniformBuffer, {},
                                           bufferInfo};
        device.updateDescriptorSets(write, {}, d);
    }
    return {};
}

std::expected<void, core::Error> FramePresenter::createPipeline(vk::Format format) {
    const Dispatch& d = *ctx_.dispatch;

    const std::array stages = {
        vk::PipelineShaderStageCreateInfo{
            {}, vk::ShaderStageFlagBits::eVertex, vertModule_, "main"},
        vk::PipelineShaderStageCreateInfo{
            {}, vk::ShaderStageFlagBits::eFragment, fragModule_, "main"},
    };
    const vk::PipelineVertexInputStateCreateInfo vertexInput{};
    const vk::PipelineInputAssemblyStateCreateInfo inputAssembly{
        {}, vk::PrimitiveTopology::eTriangleList, VK_FALSE};
    const vk::PipelineViewportStateCreateInfo viewportState{{}, 1, nullptr, 1, nullptr};
    const vk::PipelineRasterizationStateCreateInfo rasterization{{},
                                                                 VK_FALSE,
                                                                 VK_FALSE,
                                                                 vk::PolygonMode::eFill,
                                                                 vk::CullModeFlagBits::eNone,
                                                                 vk::FrontFace::eCounterClockwise,
                                                                 VK_FALSE,
                                                                 0.0F,
                                                                 0.0F,
                                                                 0.0F,
                                                                 1.0F};
    const vk::PipelineMultisampleStateCreateInfo multisample{{}, vk::SampleCountFlagBits::e1};
    const vk::PipelineColorBlendAttachmentState blendAttachment{
        VK_FALSE,
        vk::BlendFactor::eOne,
        vk::BlendFactor::eZero,
        vk::BlendOp::eAdd,
        vk::BlendFactor::eOne,
        vk::BlendFactor::eZero,
        vk::BlendOp::eAdd,
        vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
            vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA};
    const vk::PipelineColorBlendStateCreateInfo colorBlend{
        {}, VK_FALSE, vk::LogicOp::eCopy, blendAttachment};
    const std::array dynamicStates = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamicState{{}, dynamicStates};
    const vk::PipelineRenderingCreateInfo renderingInfo{0, format};

    vk::GraphicsPipelineCreateInfo info{{},      stages,         &vertexInput,   &inputAssembly,
                                        nullptr, &viewportState, &rasterization, &multisample,
                                        nullptr, &colorBlend,    &dynamicState,  pipelineLayout_};
    info.pNext = &renderingInfo;

    RTX_VK_ASSIGN(pipeline_,
                  unwrap(ctx_.device.createGraphicsPipeline(vk::PipelineCache{}, info, nullptr, d),
                         "vkCreateGraphicsPipelines(present_frame)"));
    pipelineFormat_ = format;
    return {};
}

void FramePresenter::destroyPipeline() {
    if (pipeline_) {
        ctx_.device.destroyPipeline(pipeline_, nullptr, *ctx_.dispatch);
        pipeline_ = vk::Pipeline{};
    }
    pipelineFormat_ = vk::Format::eUndefined;
}

std::expected<void, core::Error> FramePresenter::setSwapchainFormat(vk::Format format) {
    if (format == pipelineFormat_) {
        return {};
    }
    destroyPipeline();
    return createPipeline(format);
}

void FramePresenter::destroy() {
    if (!ctx_.device) {
        return;
    }
    const Dispatch& d = *ctx_.dispatch;
    vk::Device device = ctx_.device;

    destroyPipeline();
    for (Slot& slot : slots_) {
        slot.staging.destroy(ctx_.allocator);
        slot.uniforms.destroy(ctx_.allocator);
    }
    slots_.clear();
    frameBuffer_.destroy(ctx_.allocator);
    frameExtent_ = {};

    if (fragModule_) {
        device.destroyShaderModule(fragModule_, nullptr, d);
        fragModule_ = vk::ShaderModule{};
    }
    if (vertModule_) {
        device.destroyShaderModule(vertModule_, nullptr, d);
        vertModule_ = vk::ShaderModule{};
    }
    if (pipelineLayout_) {
        device.destroyPipelineLayout(pipelineLayout_, nullptr, d);
        pipelineLayout_ = vk::PipelineLayout{};
    }
    if (descriptorPool_) {
        device.destroyDescriptorPool(descriptorPool_, nullptr, d);
        descriptorPool_ = vk::DescriptorPool{};
    }
    if (setLayout_) {
        device.destroyDescriptorSetLayout(setLayout_, nullptr, d);
        setLayout_ = vk::DescriptorSetLayout{};
    }
    ctx_ = {};
}

std::expected<void, core::Error> FramePresenter::ensureFrameBuffer(render::Extent2D extent) {
    const vk::DeviceSize bytes =
        static_cast<vk::DeviceSize>(extent.pixelCount()) * sizeof(glm::vec4);
    if (frameBuffer_ && frameExtent_ == extent) {
        return {};
    }
    // The previous buffer may still be read by the frame in flight: wait before replacing it.
    if (frameBuffer_) {
        (void)ctx_.device.waitIdle(*ctx_.dispatch);
        frameBuffer_.destroy(ctx_.allocator);
    }
    RTX_VK_ASSIGN(frameBuffer_,
                  createBuffer(ctx_.allocator, ctx_.device, *ctx_.dispatch,
                               BufferDesc{.size = bytes,
                                          .usage = vk::BufferUsageFlagBits::eStorageBuffer |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress |
                                                   vk::BufferUsageFlagBits::eTransferDst,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                               "viewport frame buffer"));
    frameExtent_ = extent;
    return {};
}

std::expected<void, core::Error> FramePresenter::upload(vk::CommandBuffer cmd,
                                                        std::uint32_t frameIndex,
                                                        const render::FrameView& frame) {
    if (frame.extent.pixelCount() == 0) {
        return {};
    }
    if (frame.pixels.size() != frame.extent.pixelCount()) {
        return core::makeError(core::ErrorCode::Vulkan,
                               "FrameView pixel count does not match its extent");
    }
    const Dispatch& d = *ctx_.dispatch;
    const auto bytes = static_cast<vk::DeviceSize>(frame.pixels.size_bytes());

    RTX_VK_TRY(ensureFrameBuffer(frame.extent));

    Slot& slot = slots_[frameIndex];
    if (!slot.staging || slot.staging.size < bytes) {
        slot.staging.destroy(ctx_.allocator);
        RTX_VK_ASSIGN(
            slot.staging,
            createBuffer(ctx_.allocator, ctx_.device, d,
                         BufferDesc{.size = bytes,
                                    .usage = vk::BufferUsageFlagBits::eTransferSrc,
                                    .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                    .allocationFlags =
                                        VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
                         "viewport staging buffer"));
    }
    // RGBA32F in, RGBA32F out: a plain byte copy, no conversion.
    std::memcpy(slot.staging.mapped, frame.pixels.data(), bytes);
    RTX_VK_TRY(flushBuffer(ctx_.allocator, slot.staging, "vmaFlushAllocation(staging)"));

    // Previous frames may still read the shared frame buffer in their fragment shaders.
    const vk::BufferMemoryBarrier2 beforeCopy{vk::PipelineStageFlagBits2::eFragmentShader,
                                              vk::AccessFlagBits2::eShaderStorageRead,
                                              vk::PipelineStageFlagBits2::eCopy,
                                              vk::AccessFlagBits2::eTransferWrite,
                                              VK_QUEUE_FAMILY_IGNORED,
                                              VK_QUEUE_FAMILY_IGNORED,
                                              frameBuffer_.handle,
                                              0,
                                              VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, beforeCopy, {}}, d);

    cmd.copyBuffer(slot.staging.handle, frameBuffer_.handle, vk::BufferCopy{0, 0, bytes}, d);

    const vk::BufferMemoryBarrier2 afterCopy{vk::PipelineStageFlagBits2::eCopy,
                                             vk::AccessFlagBits2::eTransferWrite,
                                             vk::PipelineStageFlagBits2::eFragmentShader,
                                             vk::AccessFlagBits2::eShaderStorageRead,
                                             VK_QUEUE_FAMILY_IGNORED,
                                             VK_QUEUE_FAMILY_IGNORED,
                                             frameBuffer_.handle,
                                             0,
                                             VK_WHOLE_SIZE};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, afterCopy, {}}, d);
    return {};
}

void FramePresenter::draw(std::uint32_t frameIndex, vk::Extent2D framebufferExtent) {
    if (!hasFrame()) {
        return;
    }
    currentFrame_ = frameIndex;
    framebufferExtent_ = framebufferExtent;

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    panelOriginX_ = static_cast<std::int32_t>(std::lround(pos.x * scale.x));
    panelOriginY_ = static_cast<std::int32_t>(std::lround(pos.y * scale.y));
    panelRight_ = static_cast<std::int32_t>(std::lround((pos.x + avail.x) * scale.x));
    panelBottom_ = static_cast<std::int32_t>(std::lround((pos.y + avail.y) * scale.y));

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddCallback(&FramePresenter::drawCallback, this);
    drawList->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
    ImGui::Dummy(avail);
}

void FramePresenter::drawCallback(const ImDrawList* /*parentList*/, const ImDrawCmd* cmd) {
    auto* self = static_cast<FramePresenter*>(cmd->UserCallbackData);
    self->recordDraw(cmd);
}

void FramePresenter::recordDraw(const ImDrawCmd* drawCmd) {
    ImGui_ImplVulkan_RenderState* state = ImGui_ImplVulkan_GetRenderState();
    const bool external = externalAddress_ != 0;
    if (state == nullptr || !pipeline_ || (!external && !frameBuffer_)) {
        return;
    }
    const Dispatch& d = *ctx_.dispatch;
    const vk::CommandBuffer cmd{state->CommandBuffer};
    Slot& slot = slots_[currentFrame_];
    const vk::DeviceAddress frameAddress = external ? externalAddress_ : frameBuffer_.address;
    const render::Extent2D frameExtent = external ? externalExtent_ : frameExtent_;

    // Uniforms for this frame in flight (host-visible, written before the submit).
    const ViewportUniforms uniforms{
        .frameAddress = frameAddress,
        .frameWidth = frameExtent.width,
        .frameHeight = frameExtent.height,
        .panelOriginX = panelOriginX_,
        .panelOriginY = panelOriginY_,
        .srgbCompensate = isSrgb(pipelineFormat_) ? 1U : 0U,
        .pad0 = 0,
    };
    std::memcpy(slot.uniforms.mapped, &uniforms, sizeof(uniforms));
    if (auto r =
            flushBuffer(ctx_.allocator, slot.uniforms, "vmaFlushAllocation(viewport uniforms)");
        !r) {
        core::logError("{}", r.error().message);
    }

    // Scissor: the ImGui clip rect (converted to framebuffer pixels) intersected with the panel
    // rect and the framebuffer.
    const ImVec2 scale = ImGui::GetDrawData()->FramebufferScale;
    const ImVec2 off = ImGui::GetDrawData()->DisplayPos;
    auto x0 = static_cast<std::int32_t>((drawCmd->ClipRect.x - off.x) * scale.x);
    auto y0 = static_cast<std::int32_t>((drawCmd->ClipRect.y - off.y) * scale.y);
    auto x1 = static_cast<std::int32_t>((drawCmd->ClipRect.z - off.x) * scale.x);
    auto y1 = static_cast<std::int32_t>((drawCmd->ClipRect.w - off.y) * scale.y);
    x0 = std::max({x0, panelOriginX_, 0});
    y0 = std::max({y0, panelOriginY_, 0});
    x1 = std::min({x1, panelRight_, static_cast<std::int32_t>(framebufferExtent_.width)});
    y1 = std::min({y1, panelBottom_, static_cast<std::int32_t>(framebufferExtent_.height)});
    if (x1 <= x0 || y1 <= y0) {
        return;
    }

    cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline_, d);
    cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_, 0, slot.set, {}, d);
    cmd.setViewport(0,
                    vk::Viewport{0.0F, 0.0F, static_cast<float>(framebufferExtent_.width),
                                 static_cast<float>(framebufferExtent_.height), 0.0F, 1.0F},
                    d);
    cmd.setScissor(
        0,
        vk::Rect2D{vk::Offset2D{x0, y0}, vk::Extent2D{static_cast<std::uint32_t>(x1 - x0),
                                                      static_cast<std::uint32_t>(y1 - y0)}},
        d);
    cmd.draw(3, 1, 0, 0, d);
}

}  // namespace rtx::viewport::vulkan
