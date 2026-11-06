#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"

#include <cstdint>
#include <expected>
#include <memory>

// Public header of the Vulkan ray tracing pipeline backend: no Vulkan types (constitution,
// Principle II).

namespace rtx::render::vulkan_rt {

// What a device must offer for this backend (API 1.3, acceleration structures, ray tracing
// pipeline, buffer device address, deferred host operations, synchronization2, shaderInt64,
// timestamp queries).
[[nodiscard]] BackendRequirements requirements();

// `deviceId` must be a DeviceInfo::id that evaluateDevices(..., requirements()) marked
// selectable; any other id yields Error{NoCapableDevice}.
[[nodiscard]] std::expected<std::unique_ptr<Renderer>, core::Error>
createVulkanRtRenderer(const vulkan_common::VulkanInstance& instance, std::uint32_t deviceId);

}  // namespace rtx::render::vulkan_rt
