#pragma once

#include "core/error.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/interop_extensions.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "viewport/vulkan/frame_presenter.hpp"
#include "viewport/vulkan/swapchain.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace rtx::viewport::vulkan {

using render::vulkan_common::Dispatch;
using render::vulkan_common::VulkanInstance;

// The rebuildable half of the Vulkan viewport: one logical device and everything that depends
// on it (queue, allocator, command buffers, sync objects, swapchain, the ImGui Vulkan backend
// and the frame presenter). The window, surface and ImGui context live outside and survive a
// rebuild on another GPU (feature 003, research R4).
class PresentDevice {
public:
    static constexpr std::uint32_t kFramesInFlight = 2;

    struct CreateParams {
        const VulkanInstance* instance{nullptr};
        std::uint32_t deviceId{0};
        std::uint32_t queueFamily{0};  // graphics family that can present to `surface`
        vk::SurfaceKHR surface;
        vk::Extent2D framebufferSize;
        bool preferSrgb{false};
        bool vsync{false};  // FIFO present mode; default: unlimited frame rate
    };

    PresentDevice() = default;
    PresentDevice(const PresentDevice&) = delete;
    PresentDevice& operator=(const PresentDevice&) = delete;
    PresentDevice(PresentDevice&&) = delete;
    PresentDevice& operator=(PresentDevice&&) = delete;
    ~PresentDevice();

    [[nodiscard]] std::expected<void, core::Error> create(const CreateParams& params);
    void destroy();
    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(device_); }

    // Frame operations (see Viewport). beginFrame returns false when the frame must be skipped.
    [[nodiscard]] bool beginFrame(vk::Extent2D framebufferSize);
    [[nodiscard]] std::expected<void, core::Error> uploadFrame(const render::FrameView& frame);
    void drawFrame();
    [[nodiscard]] std::expected<void, core::Error> endFrame();

    [[nodiscard]] std::uint32_t deviceId() const noexcept { return params_.deviceId; }
    [[nodiscard]] const std::string& deviceName() const noexcept { return deviceName_; }
    [[nodiscard]] vk::Format swapchainFormat() const noexcept { return swapchain_.format(); }
    [[nodiscard]] const render::vulkan_common::InteropExtensions& interop() const noexcept {
        return interop_;
    }

private:
    [[nodiscard]] std::expected<void, core::Error> createDevice();
    [[nodiscard]] std::expected<void, core::Error> createSyncObjects();
    [[nodiscard]] std::expected<void, core::Error> recreateSwapchain(vk::Extent2D size);
    [[nodiscard]] std::expected<void, core::Error> initImGuiBackend();
    static PFN_vkVoidFunction imguiLoader(const char* name, void* user);

    CreateParams params_;
    Dispatch dl_;
    vk::PhysicalDevice physicalDevice_;
    vk::Device device_;
    vk::Queue queue_;
    VmaAllocator allocator_{nullptr};
    std::string deviceName_;

    Swapchain swapchain_;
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
    FramePresenter presenter_;
    render::vulkan_common::InteropExtensions interop_;
};

}  // namespace rtx::viewport::vulkan
