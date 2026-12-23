#include "viewport/vulkan/vulkan_viewport.hpp"

#include "core/log.hpp"
#include "render/device_selection.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "viewport/vulkan/present_device.hpp"

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace rtx::viewport {

render::BackendRequirements presentationRequirements() {
    return render::BackendRequirements{
        .minApiVersion = render::makeApiVersion(1, 3),
        .required = render::DeviceCapabilities::BufferDeviceAddress |
                    render::DeviceCapabilities::ShaderInt64 |
                    render::DeviceCapabilities::DynamicRendering |
                    render::DeviceCapabilities::Synchronization2,
        .requireDiscrete = false,
    };
}

namespace {

using render::DeviceCandidate;
using render::vulkan_common::check;
using render::vulkan_common::VulkanInstance;

constexpr int kDefaultWidth = 1600;
constexpr int kDefaultHeight = 900;
constexpr const char* kCannotPresent = "Cannot present to the window";

// Vsync at startup: on unless RTX_VIEWER_VSYNC=0.
[[nodiscard]] bool vsyncRequested() {
    const char* env = std::getenv("RTX_VIEWER_VSYNC");
    return env == nullptr || std::string_view{env} != "0";
}

[[nodiscard]] bool preferSrgbRequested() {
#ifdef RTX_DEBUG_BUILD
    if (const char* env = std::getenv("RTX_VIEWER_PREFER_SRGB"); env != nullptr) {
        return std::string_view{env} == "1";
    }
#endif
    return false;
}

// The default font of ImGui has no Cyrillic. Glyphs are loaded on demand, so no ranges are given.
void loadUiFont(ImGuiIO& io) {
    constexpr float kFontSize = 16.0F;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(RTX_UI_FONT_FILE, ec) ||
        io.Fonts->AddFontFromFileTTF(RTX_UI_FONT_FILE, kFontSize) == nullptr) {
        core::logWarn("Cannot load the UI font {}; Ukrainian text will not be readable",
                      RTX_UI_FONT_FILE);
    }
}

// The persistent half of the viewport (window, surface, ImGui context) plus the rebuildable
// PresentDevice (feature 003, research R4).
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
    bool waitEvents(std::chrono::milliseconds timeout) override;
    [[nodiscard]] bool beginFrame() override;
    [[nodiscard]] std::expected<void, core::Error>
    uploadFrame(const render::FrameView& frame) override {
        return present_.uploadFrame(frame);
    }
    void drawFrame() override { present_.drawFrame(); }
    [[nodiscard]] std::expected<void, core::Error> endFrame() override {
        if (!frameBegun_) {
            return core::makeError(core::ErrorCode::Vulkan, "endFrame called without beginFrame");
        }
        frameBegun_ = false;
        ImGui::Render();
        return present_.endFrame();
    }
    [[nodiscard]] std::string_view presentDeviceName() const override {
        return present_.deviceName();
    }
    [[nodiscard]] std::vector<DeviceCandidate> presentDevices() const override {
        return presentDevices_;
    }
    [[nodiscard]] std::uint32_t presentDeviceId() const override { return present_.deviceId(); }
    [[nodiscard]] std::expected<void, SetDeviceError> setDevice(std::uint32_t deviceId) override;
    [[nodiscard]] bool minimized() const override {
        int w = 0;
        int h = 0;
        glfwGetFramebufferSize(window_, &w, &h);
        return w <= 0 || h <= 0;
    }
    [[nodiscard]] bool vsync() const override { return present_.vsync(); }
    [[nodiscard]] bool vsyncCanBeOff() const override { return present_.vsyncCanBeOff(); }
    void setVsync(bool enabled) override {
        vsync_ = enabled;
        present_.setVsync(enabled);
    }

    // GPU frame path: forwarded to the present device (which owns the shared frames).
    [[nodiscard]] InteropSupport interopSupport() const override {
        return present_.interopSupport();
    }
    [[nodiscard]] std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    createSharedFrames(render::Extent2D extent, std::uint32_t count, bool exportSemaphores,
                       render::HandleKind kind) override {
        return present_.createSharedFrames(extent, count, exportSemaphores, kind);
    }
    [[nodiscard]] std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    exportSharedFrames(render::HandleKind kind) override {
        return present_.exportSharedFrames(kind);
    }
    void destroySharedFrames() override { present_.destroySharedFrames(); }
    [[nodiscard]] std::expected<void, core::Error>
    presentSharedFrame(std::uint32_t slot, std::uint64_t frameNumber, bool gpuSync) override {
        return present_.presentSharedFrame(slot, frameNumber, gpuSync);
    }
    void waitForFrameReads() override { present_.waitForFrameReads(); }
    [[nodiscard]] bool waitRenderDone(std::uint64_t frameNumber,
                                      std::chrono::milliseconds timeout) override {
        return present_.waitRenderDone(frameNumber, timeout);
    }
    [[nodiscard]] std::expected<std::vector<glm::vec4>, core::Error>
    readbackSharedFrame(std::uint32_t slot) override {
        return present_.readbackSharedFrame(slot);
    }

private:
    [[nodiscard]] std::expected<void, core::Error> evaluatePresentDevices();
    [[nodiscard]] vk::Extent2D framebufferSize() const;
    [[nodiscard]] vulkan::PresentDevice::CreateParams paramsFor(std::uint32_t deviceId) const;
    void shutdown();

    const VulkanInstance* instance_{nullptr};
    GLFWwindow* window_{nullptr};
    vk::SurfaceKHR surface_;
    bool preferSrgb_{false};
    bool vsync_{true};  // the user's choice; kept when the device changes
    bool imguiContext_{false};
    bool frameBegun_{false};

    // Presentable devices (cached: the device list does not change) and the queue family
    // that can present for each presentable one.
    std::vector<DeviceCandidate> presentDevices_;
    std::vector<std::uint32_t> presentQueueFamilies_;  // indexed by DeviceInfo::id

    vulkan::PresentDevice present_;
};

vk::Extent2D VulkanViewport::framebufferSize() const {
    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(window_, &w, &h);
    return vk::Extent2D{static_cast<std::uint32_t>(std::max(w, 1)),
                        static_cast<std::uint32_t>(std::max(h, 1))};
}

vulkan::PresentDevice::CreateParams VulkanViewport::paramsFor(std::uint32_t deviceId) const {
    return vulkan::PresentDevice::CreateParams{
        .instance = instance_,
        .deviceId = deviceId,
        .queueFamily = presentQueueFamilies_[deviceId],
        .surface = surface_,
        .framebufferSize = framebufferSize(),
        .preferSrgb = preferSrgb_,
        .vsync = vsync_,
    };
}

std::expected<void, core::Error> VulkanViewport::evaluatePresentDevices() {
    const auto& physicalDevices = instance_->impl().physicalDevices;
    const auto devices = instance_->devices();
    presentDevices_ = render::evaluateDevices(devices, presentationRequirements());
    presentQueueFamilies_.assign(physicalDevices.size(), 0);

    for (DeviceCandidate& candidate : presentDevices_) {
        const vk::PhysicalDevice pd = physicalDevices[candidate.info.id];
        auto exts = pd.enumerateDeviceExtensionProperties();
        const bool hasSwapchain =
            exts.result == vk::Result::eSuccess &&
            std::ranges::any_of(exts.value, [](const vk::ExtensionProperties& e) {
                return std::string_view{e.extensionName.data()} == VK_KHR_SWAPCHAIN_EXTENSION_NAME;
            });
        std::optional<std::uint32_t> family;
        if (hasSwapchain) {
            const auto families = pd.getQueueFamilyProperties();
            for (std::uint32_t f = 0; f < families.size() && !family; ++f) {
                if (!(families[f].queueFlags & vk::QueueFlagBits::eGraphics)) {
                    continue;
                }
                const auto support = pd.getSurfaceSupportKHR(f, surface_);
                if (support.result == vk::Result::eSuccess && support.value == VK_TRUE) {
                    family = f;
                }
            }
        }
        if (family) {
            presentQueueFamilies_[candidate.info.id] = *family;
        } else {
            candidate.selectable = false;
            if (!candidate.reason.empty()) {
                candidate.reason += "; ";
            }
            candidate.reason += kCannotPresent;
        }
    }
    return {};
}

std::expected<void, core::Error>
VulkanViewport::init(const VulkanInstance& instance,
                     std::optional<std::uint32_t> preferredDeviceId) {
    instance_ = &instance;
    preferSrgb_ = preferSrgbRequested();
    vsync_ = vsyncRequested();

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    window_ = glfwCreateWindow(kDefaultWidth, kDefaultHeight, "rtx-viewer", nullptr, nullptr);
    if (window_ == nullptr) {
        return core::makeError(core::ErrorCode::Vulkan, "glfwCreateWindow failed");
    }

    VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
    RTX_VK_TRY(
        check(glfwCreateWindowSurface(instance.impl().instance, window_, nullptr, &rawSurface),
              "glfwCreateWindowSurface"));
    surface_ = vk::SurfaceKHR{rawSurface};

    RTX_VK_TRY(evaluatePresentDevices());

    // Default: the preferred (renderer's) device when it can present, else the first that can.
    std::optional<std::uint32_t> chosen;
    if (preferredDeviceId) {
        for (const DeviceCandidate& c : presentDevices_) {
            if (c.info.id == *preferredDeviceId && c.selectable) {
                chosen = c.info.id;
            }
        }
    }
    if (!chosen) {
        for (const DeviceCandidate& c : presentDevices_) {
            if (c.selectable) {
                chosen = c.info.id;
                break;
            }
        }
    }
    if (!chosen) {
        std::string reasons;
        for (const DeviceCandidate& c : presentDevices_) {
            reasons += c.info.name + ": " + c.reason + "; ";
        }
        return core::makeError(core::ErrorCode::Vulkan,
                               "No Vulkan device can present to the window: " + reasons);
    }

    // ImGui context and the GLFW backend live as long as the window; the Vulkan backend of
    // ImGui belongs to the PresentDevice.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;  // the dock layout is rebuilt on every start
    ImGui::StyleColorsDark();
    loadUiFont(io);
    if (!ImGui_ImplGlfw_InitForVulkan(window_, true)) {
        return core::makeError(core::ErrorCode::Vulkan, "ImGui_ImplGlfw_InitForVulkan failed");
    }
    imguiContext_ = true;

    RTX_VK_TRY(present_.create(paramsFor(*chosen)));
    return {};
}

std::expected<void, Viewport::SetDeviceError> VulkanViewport::setDevice(std::uint32_t deviceId) {
    if (deviceId == present_.deviceId() && present_.valid()) {
        return {};
    }
    if (frameBegun_) {
        return std::unexpected(
            SetDeviceError{.error = core::Error{.code = core::ErrorCode::Vulkan,
                                                .message = "setDevice called inside a frame"},
                           .fatal = false});
    }
    const auto candidate = std::ranges::find_if(
        presentDevices_, [&](const DeviceCandidate& c) { return c.info.id == deviceId; });
    if (candidate == presentDevices_.end() || !candidate->selectable) {
        return std::unexpected(
            SetDeviceError{.error = core::Error{.code = core::ErrorCode::NoCapableDevice,
                                                .message = candidate == presentDevices_.end()
                                                               ? std::string{"unknown device id"}
                                                               : candidate->reason},
                           .fatal = false});
    }

    const std::uint32_t previous = present_.deviceId();
    present_.destroy();
    auto created = present_.create(paramsFor(deviceId));
    if (!created) {
        core::logError("Viewport rebuild on {} failed: {}", candidate->info.name,
                       created.error().message);
        if (auto restored = present_.create(paramsFor(previous)); !restored) {
            core::logError("Viewport restore failed: {}", restored.error().message);
            return std::unexpected(SetDeviceError{.error = created.error(), .fatal = true});
        }
    }
    // ImGui_ImplVulkan_Shutdown() destroys the platform windows, which clears the main
    // viewport's platform handle; the GLFW backend (still alive) reads it every frame.
    ImGui::GetMainViewport()->PlatformHandle = window_;
    if (!created) {
        return std::unexpected(SetDeviceError{.error = created.error(), .fatal = false});
    }
    return {};
}

void VulkanViewport::shutdown() {
    present_.destroy();
    if (imguiContext_) {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        imguiContext_ = false;
    }
    if (surface_ && instance_ != nullptr) {
        instance_->impl().instance.destroySurfaceKHR(surface_);
        surface_ = vk::SurfaceKHR{};
    }
    if (window_ != nullptr) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
}

bool VulkanViewport::waitEvents(std::chrono::milliseconds timeout) {
    // GLFW does not tell why the wait ended.
    const auto start = std::chrono::steady_clock::now();
    glfwWaitEventsTimeout(std::chrono::duration<double>(timeout).count());
    return std::chrono::steady_clock::now() - start < timeout;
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
    if (!present_.beginFrame(
            vk::Extent2D{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)})) {
        return false;
    }
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    frameBegun_ = true;
    return true;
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
