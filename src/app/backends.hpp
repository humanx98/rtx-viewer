#pragma once

#include "core/error.hpp"
#include "render/backend_registry.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"

#include <cstdint>
#include <expected>
#include <memory>

namespace rtx::app {

// Creates the renderer for `backend` on `deviceId` (a DeviceInfo::id selectable for it).
[[nodiscard]] std::expected<std::unique_ptr<render::Renderer>, core::Error>
createRenderer(render::BackendId backend, const render::vulkan_common::VulkanInstance& instance,
               std::uint32_t deviceId);

}  // namespace rtx::app
