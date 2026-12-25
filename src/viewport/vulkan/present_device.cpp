#include "viewport/vulkan/present_device.hpp"

#include "core/log.hpp"

#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <vector>

namespace rtx::viewport::vulkan {

using render::vulkan_common::check;
using render::vulkan_common::unwrap;

namespace {

// #0e0f12, where there is no picture.
constexpr std::array kWindowColor{14.0F / 255.0F, 15.0F / 255.0F, 18.0F / 255.0F, 1.0F};

void imguiCheckResult(VkResult err) {
    if (err != VK_SUCCESS) {
        core::logError("[imgui/vulkan] VkResult {}", vk::to_string(static_cast<vk::Result>(err)));
    }
}

}  // namespace

PresentDevice::~PresentDevice() {
    destroy();
}

PFN_vkVoidFunction PresentDevice::imguiLoader(const char* name, void* user) {
    // Instance-level lookup works for every function (device functions go through the
    // loader's dispatch); asking vkGetDeviceProcAddr for instance functions is invalid.
    auto* self = static_cast<PresentDevice*>(user);
    const auto& impl = self->params_.instance->impl();
    return impl.getInstanceProcAddr(impl.instance, name);
}

std::expected<void, core::Error> PresentDevice::createDevice() {
    const auto& impl = params_.instance->impl();
    physicalDevice_ = impl.physicalDevices[params_.deviceId];
    deviceName_ = std::string{physicalDevice_.getProperties().deviceName.data()};

    const float priority = 1.0F;
    const vk::DeviceQueueCreateInfo queueInfo{{}, params_.queueFamily, 1, &priority};
    std::vector<const char*> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    interop_ = render::vulkan_common::queryInteropExtensions(physicalDevice_, extensions);

    vk::PhysicalDeviceVulkan13Features vk13;
    vk13.dynamicRendering = VK_TRUE;
    vk13.synchronization2 = VK_TRUE;
    vk13.shaderDemoteToHelperInvocation = VK_TRUE;  // `discard` in present_frame.frag
    vk::PhysicalDeviceVulkan12Features vk12;
    vk12.bufferDeviceAddress = VK_TRUE;
    vk12.timelineSemaphore = VK_TRUE;  // GPU frame path handover
    vk12.pNext = &vk13;
    vk::PhysicalDeviceFeatures2 features2;
    features2.features.shaderInt64 = VK_TRUE;
    features2.pNext = &vk12;

    vk::DeviceCreateInfo info{{}, queueInfo, {}, extensions, nullptr};
    info.pNext = &features2;

    RTX_VK_ASSIGN(device_, unwrap(physicalDevice_.createDevice(info), "vkCreateDevice(viewport)"));
    dl_.init(static_cast<VkInstance>(impl.instance), impl.getInstanceProcAddr,
             static_cast<VkDevice>(device_), VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr);
    queue_ = device_.getQueue(params_.queueFamily, 0, dl_);

    RTX_VK_ASSIGN(allocator_, render::vulkan_common::createAllocator(
                                  impl, physicalDevice_, device_, dl_,
                                  VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT));

    RTX_VK_ASSIGN(
        commandPool_,
        unwrap(device_.createCommandPool(
                   vk::CommandPoolCreateInfo{vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
                                             params_.queueFamily},
                   nullptr, dl_),
               "vkCreateCommandPool(viewport)"));
    RTX_VK_ASSIGN(const auto buffers,
                  unwrap(device_.allocateCommandBuffers(
                             vk::CommandBufferAllocateInfo{
                                 commandPool_, vk::CommandBufferLevel::ePrimary, kFramesInFlight},
                             dl_),
                         "vkAllocateCommandBuffers(viewport)"));
    std::ranges::copy(buffers, commandBuffers_.begin());
    return {};
}

std::expected<void, core::Error> PresentDevice::createSyncObjects() {
    for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
        RTX_VK_ASSIGN(
            inFlightFences_[i],
            unwrap(device_.createFence(vk::FenceCreateInfo{vk::FenceCreateFlagBits::eSignaled},
                                       nullptr, dl_),
                   "vkCreateFence"));
        RTX_VK_ASSIGN(imageAvailable_[i],
                      unwrap(device_.createSemaphore(vk::SemaphoreCreateInfo{}, nullptr, dl_),
                             "vkCreateSemaphore"));
    }
    return {};
}

std::expected<void, core::Error> PresentDevice::recreateSwapchain(vk::Extent2D size) {
    (void)device_.waitIdle(dl_);
    const vk::PresentModeKHR previousMode = swapchain_.presentMode();
    RTX_VK_TRY(swapchain_.create(Swapchain::Params{.physicalDevice = physicalDevice_,
                                                   .device = device_,
                                                   .dispatch = &dl_,
                                                   .surface = params_.surface,
                                                   .preferSrgb = params_.preferSrgb,
                                                   .vsync = params_.vsync},
                                 size));

    // One render-finished semaphore per swapchain image.
    for (const vk::Semaphore s : renderFinished_) {
        device_.destroySemaphore(s, nullptr, dl_);
    }
    renderFinished_.clear();
    for (std::uint32_t i = 0; i < swapchain_.imageCount(); ++i) {
        RTX_VK_ASSIGN(const vk::Semaphore s,
                      unwrap(device_.createSemaphore(vk::SemaphoreCreateInfo{}, nullptr, dl_),
                             "vkCreateSemaphore"));
        renderFinished_.push_back(s);
    }
    if (presenter_.hasFrame() || imguiInitialized_) {
        RTX_VK_TRY(presenter_.setSwapchainFormat(swapchain_.format()));
    }
    if (imguiInitialized_) {
        ImGui_ImplVulkan_SetMinImageCount(std::max(2U, swapchain_.minImageCount()));
        if (swapchain_.presentMode() != previousMode) {
            core::logInfo("Viewport: present mode {}", vk::to_string(swapchain_.presentMode()));
        }
    }
    needsRecreate_ = false;
    return {};
}

std::expected<void, core::Error> PresentDevice::initImGuiBackend() {
    const auto& impl = params_.instance->impl();
    if (!ImGui_ImplVulkan_LoadFunctions(impl.apiVersion, &PresentDevice::imguiLoader, this)) {
        return core::makeError(core::ErrorCode::Vulkan, "ImGui_ImplVulkan_LoadFunctions failed");
    }

    const auto colorFormat = static_cast<VkFormat>(swapchain_.format());
    VkPipelineRenderingCreateInfoKHR renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachmentFormats = &colorFormat;

    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = impl.apiVersion;
    info.Instance = impl.instance;
    info.PhysicalDevice = physicalDevice_;
    info.Device = device_;
    info.QueueFamily = params_.queueFamily;
    info.Queue = queue_;
    info.DescriptorPoolSize = 16;
    info.MinImageCount = std::max(2U, swapchain_.minImageCount());
    info.ImageCount = std::max(info.MinImageCount, swapchain_.imageCount());
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.PipelineRenderingCreateInfo = renderingInfo;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.CheckVkResultFn = &imguiCheckResult;
    if (!ImGui_ImplVulkan_Init(&info)) {
        return core::makeError(core::ErrorCode::Vulkan, "ImGui_ImplVulkan_Init failed");
    }
    imguiInitialized_ = true;
    return {};
}

std::expected<void, core::Error> PresentDevice::create(const CreateParams& params) {
    params_ = params;
    auto result = [&]() -> std::expected<void, core::Error> {
        RTX_VK_TRY(createDevice());
        RTX_VK_TRY(createSyncObjects());
        RTX_VK_TRY(recreateSwapchain(params_.framebufferSize));
        RTX_VK_TRY(initImGuiBackend());
        RTX_VK_TRY(presenter_.create(FramePresenter::Context{.device = device_,
                                                             .dispatch = &dl_,
                                                             .allocator = allocator_,
                                                             .framesInFlight = kFramesInFlight},
                                     swapchain_.format()));
        return {};
    }();
    if (!result) {
        destroy();
        return result;
    }
    core::logInfo("Viewport: presenting on {} (swapchain format {}{}, present mode {})",
                  deviceName_, vk::to_string(swapchain_.format()),
                  isSrgb(swapchain_.format()) ? ", sRGB compensated" : "",
                  vk::to_string(swapchain_.presentMode()));
    return {};
}

void PresentDevice::destroy() {
    if (device_) {
        (void)device_.waitIdle(dl_);
    }
    sharedFrames_.destroy();
    presenter_.destroy();
    if (imguiInitialized_) {
        ImGui_ImplVulkan_Shutdown();
        imguiInitialized_ = false;
    }
    if (device_) {
        for (const vk::Semaphore s : renderFinished_) {
            device_.destroySemaphore(s, nullptr, dl_);
        }
        renderFinished_.clear();
        for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
            if (imageAvailable_[i]) {
                device_.destroySemaphore(imageAvailable_[i], nullptr, dl_);
            }
            if (inFlightFences_[i]) {
                device_.destroyFence(inFlightFences_[i], nullptr, dl_);
            }
        }
        imageAvailable_ = {};
        inFlightFences_ = {};
        fenceSubmitted_ = {};
        swapchain_.destroy();
        if (commandPool_) {
            device_.destroyCommandPool(commandPool_, nullptr, dl_);
            commandPool_ = vk::CommandPool{};
        }
        commandBuffers_ = {};
        if (allocator_ != nullptr) {
            vmaDestroyAllocator(allocator_);
            allocator_ = nullptr;
        }
        device_.destroy(nullptr, dl_);
        device_ = vk::Device{};
    }
    queue_ = vk::Queue{};
    physicalDevice_ = vk::PhysicalDevice{};
    frameIndex_ = 0;
    imageIndex_ = 0;
    frameBegun_ = false;
    needsRecreate_ = false;
}

void PresentDevice::setVsync(bool enabled) {
    if (params_.vsync != enabled) {
        params_.vsync = enabled;
        needsRecreate_ = true;
    }
}

bool PresentDevice::beginFrame(vk::Extent2D size) {
    if (needsRecreate_ || size != swapchain_.extent()) {
        if (auto r = recreateSwapchain(size); !r) {
            core::logError("Swapchain recreation failed: {}", r.error().message);
            return false;
        }
    }

    const vk::Fence fence = inFlightFences_[frameIndex_];
    if (auto r = check(device_.waitForFences(fence, VK_TRUE, UINT64_MAX, dl_), "vkWaitForFences");
        !r) {
        core::logError("{}", r.error().message);
        return false;
    }
    fenceSubmitted_[frameIndex_] = false;

    auto acquired = swapchain_.acquire(imageAvailable_[frameIndex_]);
    if (!acquired) {
        core::logError("{}", acquired.error().message);
        return false;
    }
    if (acquired->first == Swapchain::AcquireStatus::OutOfDate) {
        needsRecreate_ = true;
        return false;
    }
    imageIndex_ = acquired->second;

    (void)device_.resetFences(fence, dl_);
    const vk::CommandBuffer cmd = commandBuffers_[frameIndex_];
    (void)cmd.reset({}, dl_);
    if (auto r = check(
            cmd.begin(vk::CommandBufferBeginInfo{vk::CommandBufferUsageFlagBits::eOneTimeSubmit},
                      dl_),
            "vkBeginCommandBuffer");
        !r) {
        core::logError("{}", r.error().message);
        return false;
    }

    ImGui_ImplVulkan_NewFrame();
    frameBegun_ = true;
    return true;
}

std::expected<void, core::Error> PresentDevice::uploadFrame(const render::FrameView& frame) {
    if (!frameBegun_) {
        return core::makeError(core::ErrorCode::Vulkan, "uploadFrame called outside a frame");
    }
    presenter_.clearExternalFrame();
    pendingShared_.reset();
    return presenter_.upload(commandBuffers_[frameIndex_], frameIndex_, frame);
}

Viewport::InteropSupport PresentDevice::interopSupport() const {
    return Viewport::InteropSupport{.exportMemory = interop_.exportMemory(),
                                    .exportSemaphores = interop_.exportSemaphores(),
                                    .reason = interop_.missing()};
}

std::expected<std::vector<render::SharedFrameHandle>, core::Error>
PresentDevice::createSharedFrames(render::Extent2D extent, std::uint32_t count,
                                  bool exportSemaphores, render::HandleKind kind) {
    presenter_.clearExternalFrame();
    pendingShared_.reset();
    RTX_VK_TRY(sharedFrames_.create(SharedFrameSet::Context{.physicalDevice = physicalDevice_,
                                                            .device = device_,
                                                            .dispatch = &dl_,
                                                            .allocator = allocator_,
                                                            .commandPool = commandPool_,
                                                            .queue = queue_,
                                                            .extensions = interop_},
                                    extent, count, exportSemaphores));
    return sharedFrames_.exportHandles(kind);
}

std::expected<std::vector<render::SharedFrameHandle>, core::Error>
PresentDevice::exportSharedFrames(render::HandleKind kind) {
    if (!sharedFrames_.valid()) {
        return core::makeError(core::ErrorCode::Interop, "export failed: no shared frames");
    }
    return sharedFrames_.exportHandles(kind);
}

void PresentDevice::destroySharedFrames() {
    presenter_.clearExternalFrame();
    pendingShared_.reset();
    sharedFrames_.destroy();
}

std::expected<void, core::Error>
PresentDevice::presentSharedFrame(std::uint32_t slot, std::uint64_t frameNumber, bool gpuSync) {
    if (!frameBegun_) {
        return core::makeError(core::ErrorCode::Interop, "presentSharedFrame outside a frame");
    }
    if (!sharedFrames_.valid() || slot >= sharedFrames_.slotCount()) {
        return core::makeError(core::ErrorCode::Interop, "presentSharedFrame: no such slot");
    }
    if (gpuSync && !sharedFrames_.hasSemaphores()) {
        return core::makeError(core::ErrorCode::Interop, "presentSharedFrame: no semaphores");
    }
    presenter_.setExternalFrame(sharedFrames_.slotAddress(slot), sharedFrames_.extent());
    pendingShared_ = PendingShared{.slot = slot, .frameNumber = frameNumber, .gpuSync = gpuSync};
    return {};
}

void PresentDevice::waitForFrameReads() {
    if (!device_) {
        return;
    }
    // Only fences with an outstanding submit: the current frame's fence was reset in
    // beginFrame and is submitted in endFrame, after this call.
    for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
        if (fenceSubmitted_[i]) {
            (void)device_.waitForFences(inFlightFences_[i], VK_TRUE, UINT64_MAX, dl_);
            fenceSubmitted_[i] = false;
        }
    }
}

bool PresentDevice::waitRenderDone(std::uint64_t frameNumber, std::chrono::milliseconds timeout) {
    return sharedFrames_.waitRenderDone(frameNumber, timeout);
}

std::expected<std::vector<glm::vec4>, core::Error>
PresentDevice::readbackSharedFrame(std::uint32_t slot) {
    return sharedFrames_.readback(slot);
}

void PresentDevice::drawFrame() {
    if (!frameBegun_) {
        return;
    }
    presenter_.draw(frameIndex_, swapchain_.extent());
}

std::expected<void, core::Error> PresentDevice::endFrame() {
    if (!frameBegun_) {
        return core::makeError(core::ErrorCode::Vulkan, "endFrame called without beginFrame");
    }
    frameBegun_ = false;

    const vk::CommandBuffer cmd = commandBuffers_[frameIndex_];
    const vk::Image image = swapchain_.image(imageIndex_);
    const vk::ImageSubresourceRange colorRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};

    const vk::ImageMemoryBarrier2 toColor{vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                                          vk::AccessFlagBits2::eNone,
                                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                                          vk::AccessFlagBits2::eColorAttachmentWrite,
                                          vk::ImageLayout::eUndefined,
                                          vk::ImageLayout::eColorAttachmentOptimal,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          VK_QUEUE_FAMILY_IGNORED,
                                          image,
                                          colorRange};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, {}, toColor}, dl_);

    const vk::RenderingAttachmentInfo colorAttachment{
        swapchain_.imageView(imageIndex_), vk::ImageLayout::eColorAttachmentOptimal,
        vk::ResolveModeFlagBits::eNone,    {},
        vk::ImageLayout::eUndefined,       vk::AttachmentLoadOp::eClear,
        vk::AttachmentStoreOp::eStore,     vk::ClearValue{vk::ClearColorValue{kWindowColor}}};
    const vk::RenderingInfo renderingInfo{
        {}, vk::Rect2D{{0, 0}, swapchain_.extent()}, 1, 0, colorAttachment};
    cmd.beginRendering(renderingInfo, dl_);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    cmd.endRendering(dl_);

    const vk::ImageMemoryBarrier2 toPresent{vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                                            vk::AccessFlagBits2::eColorAttachmentWrite,
                                            vk::PipelineStageFlagBits2::eBottomOfPipe,
                                            vk::AccessFlagBits2::eNone,
                                            vk::ImageLayout::eColorAttachmentOptimal,
                                            vk::ImageLayout::ePresentSrcKHR,
                                            VK_QUEUE_FAMILY_IGNORED,
                                            VK_QUEUE_FAMILY_IGNORED,
                                            image,
                                            colorRange};
    cmd.pipelineBarrier2(vk::DependencyInfo{{}, {}, {}, toPresent}, dl_);
    RTX_VK_TRY(check(cmd.end(dl_), "vkEndCommandBuffer"));

    std::vector<vk::SemaphoreSubmitInfo> waits = {vk::SemaphoreSubmitInfo{
        imageAvailable_[frameIndex_], 0, vk::PipelineStageFlagBits2::eColorAttachmentOutput}};
    std::vector<vk::SemaphoreSubmitInfo> signals = {vk::SemaphoreSubmitInfo{
        renderFinished_[imageIndex_], 0, vk::PipelineStageFlagBits2::eAllCommands}};
    if (pendingShared_ && pendingShared_->gpuSync) {
        // GPU frame path: read the slot only after the renderer signalled it, and tell the
        // renderer when the read is over (timeline values = frame numbers).
        waits.emplace_back(sharedFrames_.renderDone(), pendingShared_->frameNumber,
                           vk::PipelineStageFlagBits2::eFragmentShader);
        signals.emplace_back(sharedFrames_.readDone(), pendingShared_->frameNumber,
                             vk::PipelineStageFlagBits2::eAllCommands);
    }
    pendingShared_.reset();
    const vk::CommandBufferSubmitInfo cmdInfo{cmd};
    const vk::SubmitInfo2 submit{{}, waits, cmdInfo, signals};
    RTX_VK_TRY(check(queue_.submit2(submit, inFlightFences_[frameIndex_], dl_), "vkQueueSubmit2"));
    fenceSubmitted_[frameIndex_] = true;

    RTX_VK_ASSIGN(const bool recreate,
                  swapchain_.present(queue_, renderFinished_[imageIndex_], imageIndex_));
    if (recreate) {
        needsRecreate_ = true;
    }
    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
    return {};
}

}  // namespace rtx::viewport::vulkan
