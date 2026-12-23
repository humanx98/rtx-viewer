#pragma once

#include "core/error.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace rtx::viewport::vulkan {

using render::vulkan_common::Dispatch;

// Picks the swapchain format from what the surface reports: UNORM formats are preferred,
// otherwise the first reported one; never fails because a particular format is missing. With
// `preferSrgb`, an *_SRGB format is preferred instead (debug validation of sRGB compensation).
[[nodiscard]] vk::SurfaceFormatKHR
chooseSurfaceFormat(std::span<const vk::SurfaceFormatKHR> available, bool preferSrgb);

[[nodiscard]] bool isSrgb(vk::Format format) noexcept;

// Move-only owner of a VkSwapchainKHR and its image views. Present mode: FIFO (vsync) when
// `vsync` is set, otherwise the first available of IMMEDIATE, MAILBOX, FIFO (unlimited rate).
class Swapchain {
public:
    struct Params {
        vk::PhysicalDevice physicalDevice;
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        vk::SurfaceKHR surface;
        bool preferSrgb{false};
        bool vsync{true};
    };

    enum class AcquireStatus { Ok, OutOfDate };

    Swapchain() = default;
    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;
    Swapchain(Swapchain&&) = delete;
    Swapchain& operator=(Swapchain&&) = delete;
    ~Swapchain();

    // Creates (or recreates, replacing the previous swapchain) for the given framebuffer size.
    [[nodiscard]] std::expected<void, core::Error> create(const Params& params,
                                                          vk::Extent2D framebufferSize);
    void destroy();

    // Returns the image index, or OutOfDate when the swapchain must be recreated.
    [[nodiscard]] std::expected<std::pair<AcquireStatus, std::uint32_t>, core::Error>
    acquire(vk::Semaphore imageAvailable);

    // Presents `imageIndex`; returns true when the swapchain should be recreated (out of date
    // or suboptimal).
    [[nodiscard]] std::expected<bool, core::Error>
    present(vk::Queue queue, vk::Semaphore renderFinished, std::uint32_t imageIndex);

    [[nodiscard]] vk::SwapchainKHR handle() const noexcept { return swapchain_; }
    [[nodiscard]] vk::Format format() const noexcept { return format_; }
    [[nodiscard]] vk::PresentModeKHR presentMode() const noexcept { return presentMode_; }
    // The surface offers a mode that does not wait for the display.
    [[nodiscard]] bool canBeUnlimited() const noexcept { return canBeUnlimited_; }
    [[nodiscard]] vk::Extent2D extent() const noexcept { return extent_; }
    [[nodiscard]] std::uint32_t imageCount() const noexcept {
        return static_cast<std::uint32_t>(images_.size());
    }
    [[nodiscard]] std::uint32_t minImageCount() const noexcept { return minImageCount_; }
    [[nodiscard]] vk::ImageView imageView(std::uint32_t index) const { return views_[index]; }
    [[nodiscard]] vk::Image image(std::uint32_t index) const { return images_[index]; }
    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(swapchain_); }

private:
    void destroyViews();

    Params params_;
    vk::SwapchainKHR swapchain_;
    vk::Format format_{vk::Format::eUndefined};
    vk::PresentModeKHR presentMode_{vk::PresentModeKHR::eFifo};
    bool canBeUnlimited_{false};
    vk::Extent2D extent_;
    std::uint32_t minImageCount_{0};
    std::vector<vk::Image> images_;
    std::vector<vk::ImageView> views_;
};

}  // namespace rtx::viewport::vulkan
