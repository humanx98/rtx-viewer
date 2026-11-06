#include "viewport/vulkan/vulkan_viewport.hpp"

#include "core/log.hpp"
#include "render/device_selection.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "viewport/vulkan/frame_presenter.hpp"
#include "viewport/vulkan/swapchain.hpp"

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::viewport {

namespace {

using render::DeviceCapabilities;
using render::DeviceInfo;
using render::vulkan_common::check;
using render::vulkan_common::Dispatch;
using render::vulkan_common::unwrap;
using render::vulkan_common::VulkanInstance;

constexpr std::uint32_t kFramesInFlight = 2;
constexpr int kDefaultWidth = 1600;
constexpr int kDefaultHeight = 900;

[[nodiscard]] bool preferSrgbRequested() {
#ifdef RTX_DEBUG_BUILD
    if (const char* env = std::getenv("RTX_VIEWER_PREFER_SRGB"); env != nullptr) {
        return std::string_view{env} == "1";
    }
#endif
    return false;
}

void imguiCheckResult(VkResult err) {
    if (err != VK_SUCCESS) {
        core::logError("[imgui/vulkan] VkResult {}", vk::to_string(static_cast<vk::Result>(err)));
    }
}

struct PresentDeviceChoice {
    std::uint32_t deviceId{0};
    std::uint32_t queueFamily{0};
};

class VulkanViewport final : public Viewport {
public:
    VulkanViewport() = default;
    VulkanViewport(const VulkanViewport&) = delete;
    VulkanViewport& operator=(const VulkanViewport&) = delete;
    VulkanViewport(VulkanViewport&&) = delete;
    VulkanViewport& operator=(VulkanViewport&&) = delete;
    ~VulkanViewport() override { shutdown(); }

    [[nodiscard]] std::expected<void, core::Error>
    init(const VulkanInstance& instance, std::optional<std::uint32_t> preferredDeviceId);

    [[nodiscard]] bool isOpen() const override {
        return window_ != nullptr && glfwWindowShouldClose(window_) == GLFW_FALSE;
    }
    void requestClose() override {
        if (window_ != nullptr) {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
    }
    [[nodiscard]] bool beginFrame() override;
    [[nodiscard]] std::expected<void, core::Error>
    uploadFrame(const render::FrameView& frame) override;
    void drawFrame() override;
    [[nodiscard]] std::expected<void, core::Error> endFrame() override;
    [[nodiscard]] std::string_view presentDeviceName() const override { return deviceName_; }

private:
    [[nodiscard]] std::expected<PresentDeviceChoice, core::Error>
    choosePresentDevice(const VulkanInstance& instance,
                        std::optional<std::uint32_t> preferredDeviceId) const;
    [[nodiscard]] std::expected<void, core::Error> createDevice(const VulkanInstance& instance,
                                                                PresentDeviceChoice choice);
    [[nodiscard]] std::expected<void, core::Error> createSyncObjects();
    [[nodiscard]] std::expected<void, core::Error> recreateSwapchain(vk::Extent2D size);
    [[nodiscard]] std::expected<void, core::Error> initImGui(const VulkanInstance& instance);
    void shutdown();

    static PFN_vkVoidFunction imguiLoader(const char* name, void* user);

    // Window / surface (instance level).
    vk::Instance instance_;
    PFN_vkGetInstanceProcAddr getInstanceProcAddr_{nullptr};
    std::uint32_t apiVersion_{0};
    GLFWwindow* window_{nullptr};
    vk::SurfaceKHR surface_;

    // Own logical device.
    Dispatch dl_;
    vk::PhysicalDevice physicalDevice_;
    vk::Device device_;
    std::uint32_t queueFamily_{0};
    vk::Queue queue_;
    VmaAllocator allocator_{nullptr};
    std::string deviceName_;

    vulkan::Swapchain swapchain_;
    bool preferSrgb_{false};
    bool needsRecreate_{false};

    vk::CommandPool commandPool_;
    std::array<vk::CommandBuffer, kFramesInFlight> commandBuffers_{};
    std::array<vk::Fence, kFramesInFlight> inFlightFences_{};
    std::array<vk::Semaphore, kFramesInFlight> imageAvailable_{};
    std::vector<vk::Semaphore> renderFinished_;  // per swapchain image
    std::uint32_t frameIndex_{0};
    std::uint32_t imageIndex_{0};
    bool frameBegun_{false};

    bool imguiInitialized_{false};
    vulkan::FramePresenter presenter_;
};

std::expected<PresentDeviceChoice, core::Error>
VulkanViewport::choosePresentDevice(const VulkanInstance& instance,
                                    std::optional<std::uint32_t> preferredDeviceId) const {
    const auto& physicalDevices = instance.impl().physicalDevices;
    std::vector<std::uint32_t> order;
    if (preferredDeviceId && *preferredDeviceId < physicalDevices.size()) {
        order.push_back(*preferredDeviceId);
    }
    for (std::uint32_t i = 0; i < physicalDevices.size(); ++i) {
        if (!preferredDeviceId || i != *preferredDeviceId) {
            order.push_back(i);
        }
    }

    constexpr DeviceCapabilities kNeeded =
        DeviceCapabilities::BufferDeviceAddress | DeviceCapabilities::ShaderInt64 |
        DeviceCapabilities::DynamicRendering | DeviceCapabilities::Synchronization2;
    std::string reasons;
    for (const std::uint32_t id : order) {
        const vk::PhysicalDevice pd = physicalDevices[id];
        const DeviceInfo info = render::vulkan_common::queryDevice(pd, id);
        if (info.apiVersion < VK_API_VERSION_1_3 || !hasAll(info.capabilities, kNeeded)) {
            reasons += info.name + ": missing presentation features; ";
            continue;
        }
        auto exts = pd.enumerateDeviceExtensionProperties();
        const bool hasSwapchain =
            exts.result == vk::Result::eSuccess &&
            std::ranges::any_of(exts.value, [](const vk::ExtensionProperties& e) {
                return std::string_view{e.extensionName.data()} == VK_KHR_SWAPCHAIN_EXTENSION_NAME;
            });
        if (!hasSwapchain) {
            reasons += info.name + ": no VK_KHR_swapchain; ";
            continue;
        }
        const auto families = pd.getQueueFamilyProperties();
        for (std::uint32_t f = 0; f < families.size(); ++f) {
            if (!(families[f].queueFlags & vk::QueueFlagBits::eGraphics)) {
                continue;
            }
            const auto support = pd.getSurfaceSupportKHR(f, surface_);
            if (support.result == vk::Result::eSuccess && support.value == VK_TRUE) {
                return PresentDeviceChoice{.deviceId = id, .queueFamily = f};
            }
        }
        reasons += info.name + ": cannot present to the window surface; ";
    }
    return core::makeError(core::ErrorCode::Vulkan,
                           "No Vulkan device can present to the window: " + reasons);
}

std::expected<void, core::Error> VulkanViewport::createDevice(const VulkanInstance& instance,
                                                              PresentDeviceChoice choice) {
    physicalDevice_ = instance.impl().physicalDevices[choice.deviceId];
    queueFamily_ = choice.queueFamily;
    deviceName_ = std::string{physicalDevice_.getProperties().deviceName.data()};

    const float priority = 1.0F;
    const vk::DeviceQueueCreateInfo queueInfo{{}, queueFamily_, 1, &priority};
    const std::array extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    vk::PhysicalDeviceVulkan13Features vk13;
    vk13.dynamicRendering = VK_TRUE;
    vk13.synchronization2 = VK_TRUE;
    vk13.shaderDemoteToHelperInvocation = VK_TRUE;  // `discard` in present_frame.frag
    vk::PhysicalDeviceVulkan12Features vk12;
    vk12.bufferDeviceAddress = VK_TRUE;
    vk12.pNext = &vk13;
    vk::PhysicalDeviceFeatures2 features2;
    features2.features.shaderInt64 = VK_TRUE;
    features2.pNext = &vk12;

    vk::DeviceCreateInfo info{{}, queueInfo, {}, extensions, nullptr};
    info.pNext = &features2;

    RTX_VK_ASSIGN(device_, unwrap(physicalDevice_.createDevice(info), "vkCreateDevice(viewport)"));
    dl_.init(static_cast<VkInstance>(instance_), getInstanceProcAddr_,
             static_cast<VkDevice>(device_), VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr);
    queue_ = device_.getQueue(queueFamily_, 0, dl_);

    RTX_VK_ASSIGN(allocator_, render::vulkan_common::createAllocator(
                                  instance.impl(), physicalDevice_, device_, dl_,
                                  VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT));

    RTX_VK_ASSIGN(commandPool_,
                  unwrap(device_.createCommandPool(
                             vk::CommandPoolCreateInfo{
                                 vk::CommandPoolCreateFlagBits::eResetCommandBuffer, queueFamily_},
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

std::expected<void, core::Error> VulkanViewport::createSyncObjects() {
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

std::expected<void, core::Error> VulkanViewport::recreateSwapchain(vk::Extent2D size) {
    (void)device_.waitIdle(dl_);
    RTX_VK_TRY(swapchain_.create(vulkan::Swapchain::Params{.physicalDevice = physicalDevice_,
                                                           .device = device_,
                                                           .dispatch = &dl_,
                                                           .surface = surface_,
                                                           .preferSrgb = preferSrgb_},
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
    }
    needsRecreate_ = false;
    return {};
}

PFN_vkVoidFunction VulkanViewport::imguiLoader(const char* name, void* user) {
    // Instance-level lookup works for every function (device functions go through the
    // loader's dispatch); asking vkGetDeviceProcAddr for instance functions is invalid.
    auto* self = static_cast<VulkanViewport*>(user);
    return self->getInstanceProcAddr_(self->instance_, name);
}

std::expected<void, core::Error> VulkanViewport::initImGui(const VulkanInstance& instance) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;  // the dock layout is rebuilt on every start
    ImGui::StyleColorsDark();

    if (!ImGui_ImplGlfw_InitForVulkan(window_, true)) {
        return core::makeError(core::ErrorCode::Vulkan, "ImGui_ImplGlfw_InitForVulkan failed");
    }
    if (!ImGui_ImplVulkan_LoadFunctions(apiVersion_, &VulkanViewport::imguiLoader, this)) {
        return core::makeError(core::ErrorCode::Vulkan, "ImGui_ImplVulkan_LoadFunctions failed");
    }

    const auto colorFormat = static_cast<VkFormat>(swapchain_.format());
    VkPipelineRenderingCreateInfoKHR renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachmentFormats = &colorFormat;

    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = apiVersion_;
    info.Instance = instance.impl().instance;
    info.PhysicalDevice = physicalDevice_;
    info.Device = device_;
    info.QueueFamily = queueFamily_;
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

std::expected<void, core::Error>
VulkanViewport::init(const VulkanInstance& instance,
                     std::optional<std::uint32_t> preferredDeviceId) {
    instance_ = instance.impl().instance;
    getInstanceProcAddr_ = instance.impl().getInstanceProcAddr;
    apiVersion_ = instance.impl().apiVersion;
    preferSrgb_ = preferSrgbRequested();

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    window_ = glfwCreateWindow(kDefaultWidth, kDefaultHeight, "rtx-viewer", nullptr, nullptr);
    if (window_ == nullptr) {
        return core::makeError(core::ErrorCode::Vulkan, "glfwCreateWindow failed");
    }

    VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
    RTX_VK_TRY(check(glfwCreateWindowSurface(instance_, window_, nullptr, &rawSurface),
                     "glfwCreateWindowSurface"));
    surface_ = vk::SurfaceKHR{rawSurface};

    RTX_VK_ASSIGN(const PresentDeviceChoice choice,
                  choosePresentDevice(instance, preferredDeviceId));
    RTX_VK_TRY(createDevice(instance, choice));
    RTX_VK_TRY(createSyncObjects());

    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(window_, &w, &h);
    RTX_VK_TRY(recreateSwapchain(vk::Extent2D{static_cast<std::uint32_t>(std::max(w, 1)),
                                              static_cast<std::uint32_t>(std::max(h, 1))}));

    RTX_VK_TRY(initImGui(instance));
    RTX_VK_TRY(presenter_.create(vulkan::FramePresenter::Context{.device = device_,
                                                                 .dispatch = &dl_,
                                                                 .allocator = allocator_,
                                                                 .framesInFlight = kFramesInFlight},
                                 swapchain_.format()));

    core::logInfo("Viewport: presenting on {} (swapchain format {}{})", deviceName_,
                  vk::to_string(swapchain_.format()),
                  vulkan::isSrgb(swapchain_.format()) ? ", sRGB compensated" : "");
    return {};
}

void VulkanViewport::shutdown() {
    if (device_) {
        (void)device_.waitIdle(dl_);
    }
    presenter_.destroy();
    if (imguiInitialized_) {
        ImGui_ImplVulkan_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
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
        swapchain_.destroy();
        if (commandPool_) {
            device_.destroyCommandPool(commandPool_, nullptr, dl_);
            commandPool_ = vk::CommandPool{};
        }
        if (allocator_ != nullptr) {
            vmaDestroyAllocator(allocator_);
            allocator_ = nullptr;
        }
        device_.destroy(nullptr, dl_);
        device_ = vk::Device{};
    }
    if (surface_) {
        instance_.destroySurfaceKHR(surface_);
        surface_ = vk::SurfaceKHR{};
    }
    if (window_ != nullptr) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
}

bool VulkanViewport::beginFrame() {
    glfwPollEvents();
    if (!isOpen()) {
        return false;
    }

    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(window_, &w, &h);
    if (w <= 0 || h <= 0) {
        glfwWaitEventsTimeout(0.05);  // minimized: keep the loop alive without spinning
        return false;
    }
    const vk::Extent2D size{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)};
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

    auto acquired = swapchain_.acquire(imageAvailable_[frameIndex_]);
    if (!acquired) {
        core::logError("{}", acquired.error().message);
        return false;
    }
    if (acquired->first == vulkan::Swapchain::AcquireStatus::OutOfDate) {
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
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    frameBegun_ = true;
    return true;
}

std::expected<void, core::Error> VulkanViewport::uploadFrame(const render::FrameView& frame) {
    if (!frameBegun_) {
        return core::makeError(core::ErrorCode::Vulkan, "uploadFrame called outside a frame");
    }
    return presenter_.upload(commandBuffers_[frameIndex_], frameIndex_, frame);
}

void VulkanViewport::drawFrame() {
    if (!frameBegun_) {
        return;
    }
    presenter_.draw(frameIndex_, swapchain_.extent());
}

std::expected<void, core::Error> VulkanViewport::endFrame() {
    if (!frameBegun_) {
        return core::makeError(core::ErrorCode::Vulkan, "endFrame called without beginFrame");
    }
    frameBegun_ = false;
    ImGui::Render();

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
        swapchain_.imageView(imageIndex_),
        vk::ImageLayout::eColorAttachmentOptimal,
        vk::ResolveModeFlagBits::eNone,
        {},
        vk::ImageLayout::eUndefined,
        vk::AttachmentLoadOp::eClear,
        vk::AttachmentStoreOp::eStore,
        vk::ClearValue{vk::ClearColorValue{std::array{0.06F, 0.06F, 0.06F, 1.0F}}}};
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

    const vk::SemaphoreSubmitInfo wait{imageAvailable_[frameIndex_], 0,
                                       vk::PipelineStageFlagBits2::eColorAttachmentOutput};
    const vk::SemaphoreSubmitInfo signal{renderFinished_[imageIndex_], 0,
                                         vk::PipelineStageFlagBits2::eAllCommands};
    const vk::CommandBufferSubmitInfo cmdInfo{cmd};
    const vk::SubmitInfo2 submit{{}, wait, cmdInfo, signal};
    RTX_VK_TRY(check(queue_.submit2(submit, inFlightFences_[frameIndex_], dl_), "vkQueueSubmit2"));

    RTX_VK_ASSIGN(const bool recreate,
                  swapchain_.present(queue_, renderFinished_[imageIndex_], imageIndex_));
    if (recreate) {
        needsRecreate_ = true;
    }
    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
    return {};
}

}  // namespace

std::expected<std::unique_ptr<Viewport>, core::Error>
createVulkanViewport(const VulkanInstance& instance,
                     std::optional<std::uint32_t> preferredDeviceId) {
    auto viewport = std::make_unique<VulkanViewport>();
    RTX_VK_TRY(viewport->init(instance, preferredDeviceId));
    return viewport;
}

}  // namespace rtx::viewport
