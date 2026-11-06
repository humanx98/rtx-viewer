#pragma once

#include "core/error.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"
#include "viewport/viewport.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>

namespace rtx::viewport {

// Creates the GLFW window, the Vulkan swapchain and the Dear ImGui (docking) context.
// Presents on `preferredDeviceId` when that device can present to the window surface,
// otherwise on the first device that can. Requires glfwInit() to have been called.
[[nodiscard]] std::expected<std::unique_ptr<Viewport>, core::Error>
createVulkanViewport(const render::vulkan_common::VulkanInstance& instance,
                     std::optional<std::uint32_t> preferredDeviceId);

}  // namespace rtx::viewport
