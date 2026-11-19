#pragma once

#include "core/error.hpp"
#include "render/backend_registry.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <vector>

namespace rtx::app {

// Every physical device the backend's API reports, in its enumeration order (the ids are the
// DeviceInfo::id values the backend's factory accepts). Feature 004 adds the HIPRT case.
[[nodiscard]] std::vector<render::DeviceInfo>
enumerateRendererDevices(render::BackendId backend,
                         const render::vulkan_common::VulkanInstance& instance);

// Creates the renderer for `backend` on `deviceId` (a DeviceInfo::id selectable for it).
[[nodiscard]] std::expected<std::unique_ptr<render::Renderer>, core::Error>
createRenderer(render::BackendId backend, const render::vulkan_common::VulkanInstance& instance,
               std::uint32_t deviceId);

}  // namespace rtx::app
