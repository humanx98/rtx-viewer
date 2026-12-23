#include "viewport/vulkan/swapchain.hpp"

#include <algorithm>
#include <array>

namespace rtx::viewport::vulkan {

using render::vulkan_common::check;
using render::vulkan_common::unwrap;

bool isSrgb(vk::Format format) noexcept {
    switch (format) {
    case vk::Format::eB8G8R8A8Srgb:
    case vk::Format::eR8G8B8A8Srgb:
    case vk::Format::eA8B8G8R8SrgbPack32:
    case vk::Format::eB8G8R8Srgb:
    case vk::Format::eR8G8B8Srgb:
        return true;
    default:
        return false;
    }
}

vk::SurfaceFormatKHR chooseSurfaceFormat(std::span<const vk::SurfaceFormatKHR> available,
                                         bool preferSrgb) {
    if (available.empty()) {
        return vk::SurfaceFormatKHR{vk::Format::eB8G8R8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear};
    }
    if (preferSrgb) {
        const auto it = std::ranges::find_if(
            available, [](const vk::SurfaceFormatKHR& f) { return isSrgb(f.format); });
        if (it != available.end()) {
            return *it;
        }
    }
    constexpr std::array kPreferred = {vk::Format::eB8G8R8A8Unorm, vk::Format::eR8G8B8A8Unorm,
                                       vk::Format::eA2B10G10R10UnormPack32};
    for (const vk::Format wanted : kPreferred) {
        const auto it = std::ranges::find_if(
            available, [&](const vk::SurfaceFormatKHR& f) { return f.format == wanted; });
        if (it != available.end()) {
            return *it;
        }
    }
    return available.front();
}

Swapchain::~Swapchain() {
    destroy();
}

void Swapchain::destroyViews() {
    if (params_.device) {
        for (const vk::ImageView view : views_) {
            params_.device.destroyImageView(view, nullptr, *params_.dispatch);
        }
    }
    views_.clear();
    images_.clear();
}

void Swapchain::destroy() {
    destroyViews();
    if (swapchain_ && params_.device) {
        params_.device.destroySwapchainKHR(swapchain_, nullptr, *params_.dispatch);
    }
    swapchain_ = vk::SwapchainKHR{};
}

std::expected<void, core::Error> Swapchain::create(const Params& params,
                                                   vk::Extent2D framebufferSize) {
    const vk::SwapchainKHR old = swapchain_;
    destroyViews();
    params_ = params;
    const Dispatch& d = *params_.dispatch;

    RTX_VK_ASSIGN(const auto caps,
                  unwrap(params_.physicalDevice.getSurfaceCapabilitiesKHR(params_.surface),
                         "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
    RTX_VK_ASSIGN(const auto formats,
                  unwrap(params_.physicalDevice.getSurfaceFormatsKHR(params_.surface),
                         "vkGetPhysicalDeviceSurfaceFormatsKHR"));

    const vk::SurfaceFormatKHR surfaceFormat = chooseSurfaceFormat(formats, params_.preferSrgb);

    vk::Extent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFU) {
        extent.width =
            std::clamp(framebufferSize.width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(framebufferSize.height, caps.minImageExtent.height,
                                   caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0) {
        return core::makeError(core::ErrorCode::Vulkan, "Swapchain extent is zero");
    }

    std::uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0) {
        imageCount = std::min(imageCount, caps.maxImageCount);
    }

    // FIFO is always available; without vsync prefer an unsynchronised mode so the frame rate
    // (and the FPS counter) is not capped by the display refresh.
    vk::PresentModeKHR presentMode = vk::PresentModeKHR::eFifo;
    RTX_VK_ASSIGN(const auto modes,
                  unwrap(params_.physicalDevice.getSurfacePresentModesKHR(params_.surface, d),
                         "vkGetPhysicalDeviceSurfacePresentModesKHR"));
    canBeUnlimited_ = false;
    for (const vk::PresentModeKHR wanted :
         {vk::PresentModeKHR::eImmediate, vk::PresentModeKHR::eMailbox}) {
        if (std::ranges::find(modes, wanted) != modes.end()) {
            canBeUnlimited_ = true;
            presentMode = params_.vsync ? presentMode : wanted;
            break;
        }
    }
    presentMode_ = presentMode;

    const vk::SwapchainCreateInfoKHR info{
        {},
        params_.surface,
        imageCount,
        surfaceFormat.format,
        surfaceFormat.colorSpace,
        extent,
        1,
        vk::ImageUsageFlagBits::eColorAttachment,
        vk::SharingMode::eExclusive,
        {},
        caps.currentTransform,
        vk::CompositeAlphaFlagBitsKHR::eOpaque,
        presentMode,
        VK_TRUE,
        old,
    };
    RTX_VK_ASSIGN(swapchain_, unwrap(params_.device.createSwapchainKHR(info, nullptr, d),
                                     "vkCreateSwapchainKHR"));
    if (old) {
        params_.device.destroySwapchainKHR(old, nullptr, d);
    }

    format_ = surfaceFormat.format;
    extent_ = extent;
    minImageCount_ = caps.minImageCount;

    RTX_VK_ASSIGN(images_, unwrap(params_.device.getSwapchainImagesKHR(swapchain_, d),
                                  "vkGetSwapchainImagesKHR"));
    views_.reserve(images_.size());
    for (const vk::Image image : images_) {
        const vk::ImageViewCreateInfo viewInfo{
            {},      image, vk::ImageViewType::e2D,
            format_, {},    vk::ImageSubresourceRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1}};
        RTX_VK_ASSIGN(
            const vk::ImageView view,
            unwrap(params_.device.createImageView(viewInfo, nullptr, d), "vkCreateImageView"));
        views_.push_back(view);
    }
    return {};
}

std::expected<std::pair<Swapchain::AcquireStatus, std::uint32_t>, core::Error>
Swapchain::acquire(vk::Semaphore imageAvailable) {
    const auto rv = params_.device.acquireNextImageKHR(swapchain_, UINT64_MAX, imageAvailable,
                                                       vk::Fence{}, *params_.dispatch);
    switch (rv.result) {
    case vk::Result::eSuccess:
    case vk::Result::eSuboptimalKHR:
        return std::pair{AcquireStatus::Ok, rv.value};
    case vk::Result::eErrorOutOfDateKHR:
        return std::pair{AcquireStatus::OutOfDate, 0U};
    default:
        RTX_VK_TRY(check(rv.result, "vkAcquireNextImageKHR"));
        return std::pair{AcquireStatus::OutOfDate, 0U};
    }
}

std::expected<bool, core::Error> Swapchain::present(vk::Queue queue, vk::Semaphore renderFinished,
                                                    std::uint32_t imageIndex) {
    const vk::PresentInfoKHR info{renderFinished, swapchain_, imageIndex};
    const vk::Result r = queue.presentKHR(&info, *params_.dispatch);
    switch (r) {
    case vk::Result::eSuccess:
        return false;
    case vk::Result::eSuboptimalKHR:
    case vk::Result::eErrorOutOfDateKHR:
        return true;
    default:
        RTX_VK_TRY(check(r, "vkQueuePresentKHR"));
        return true;
    }
}

}  // namespace rtx::viewport::vulkan
