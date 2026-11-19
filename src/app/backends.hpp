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

// The device list of every known backend, in backend order, computed once at startup: the
// Vulkan backends share the instance's physical devices; HIPRT reports the HIP devices (or the
// reason it has none). See specs/004-hiprt-backend/contracts/registry-and-app.md.
[[nodiscard]] std::vector<render::BackendDeviceList>
enumerateBackendDeviceLists(const render::vulkan_common::VulkanInstance& instance);

// Creates the renderer for `backend` on `deviceId` (a DeviceInfo::id selectable for it from
// that backend's list). The HIPRT case ignores `instance`.
[[nodiscard]] std::expected<std::unique_ptr<render::Renderer>, core::Error>
createRenderer(render::BackendId backend, const render::vulkan_common::VulkanInstance& instance,
               std::uint32_t deviceId);

// True when creating `backend` may stall for a one-time preparation (HIPRT with a cold kernel
// cache); the UI then shows the backend's preparationText instead of the switching text.
[[nodiscard]] bool backendNeedsPreparation(render::BackendId backend);

}  // namespace rtx::app
