#pragma once

// Internal header for the Vulkan implementation directories only (render/vulkan_common,
// render/vulkan_rt, viewport/vulkan). It must never be included from shared headers
// (constitution, Principle II).
//
// Conventions (research R3): plain vk:: handles, no vk::raii / vk::Unique*; every Vulkan
// object is owned by one move-only class that destroys its handles in reverse creation order;
// results are turned into std::expected through check() / unwrap(); device loss and
// out-of-memory are fatal.

#include "core/error.hpp"
#include "core/log.hpp"
#include "render/device_info.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"

// Results are checked by the project through check()/unwrap(); vulkan.hpp must never assert
// on a non-success result (e.g. eErrorOutOfDateKHR from vkAcquireNextImageKHR). This header is
// the only place that includes vulkan.hpp, so the override is consistent across the project.
namespace rtx::render::vulkan_common::detail {
constexpr void ignoreResultAssert(bool /*condition*/) noexcept {}
}  // namespace rtx::render::vulkan_common::detail
#define VULKAN_HPP_ASSERT_ON_RESULT ::rtx::render::vulkan_common::detail::ignoreResultAssert

#include <vk_mem_alloc.h>
#include <vulkan/vulkan.hpp>
#include <vulkan/vulkan_to_string.hpp>

#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>

namespace rtx::render::vulkan_common {

// Per-device dispatcher: the Viewport and each renderer own one, initialized for their own
// logical device, so two devices on different ICDs never share device-level function pointers.
using Dispatch = VULKAN_HPP_DEFAULT_DISPATCHER_TYPE;

struct VulkanInstance::Impl {
    vk::Instance instance;
    vk::DebugUtilsMessengerEXT messenger;
    std::vector<vk::PhysicalDevice> physicalDevices;  // index == DeviceInfo::id
    PFN_vkGetInstanceProcAddr getInstanceProcAddr{nullptr};
    std::uint32_t apiVersion{0};
    bool validationEnabled{false};
};

[[nodiscard]] inline vk::Instance instanceHandle(const VulkanInstance& instance) {
    return instance.impl().instance;
}

[[nodiscard]] inline vk::PhysicalDevice physicalDeviceHandle(const VulkanInstance& instance,
                                                             std::uint32_t deviceId) {
    const auto& devices = instance.impl().physicalDevices;
    return deviceId < devices.size() ? devices[deviceId] : vk::PhysicalDevice{};
}

// Defined in vk_device_query.cpp.
[[nodiscard]] std::vector<DeviceInfo> queryDevices(const VulkanInstance::Impl& impl);
[[nodiscard]] DeviceInfo queryDevice(vk::PhysicalDevice physicalDevice, std::uint32_t id);

// ---- result handling ---------------------------------------------------------------------------

[[nodiscard]] constexpr bool isFatalResult(vk::Result r) noexcept {
    return r == vk::Result::eErrorDeviceLost || r == vk::Result::eErrorOutOfHostMemory ||
           r == vk::Result::eErrorOutOfDeviceMemory;
}

[[nodiscard]] inline std::expected<void, core::Error> check(vk::Result r, std::string_view what) {
    if (r == vk::Result::eSuccess) {
        return {};
    }
    if (isFatalResult(r)) {
        core::fatal(std::format("{}: {}", what, vk::to_string(r)));
    }
    return core::makeError(core::ErrorCode::Vulkan, std::format("{}: {}", what, vk::to_string(r)));
}

[[nodiscard]] inline std::expected<void, core::Error> check(VkResult r, std::string_view what) {
    return check(static_cast<vk::Result>(r), what);
}

template <class T>
[[nodiscard]] std::expected<T, core::Error> unwrap(vk::ResultValue<T> rv, std::string_view what) {
    if (auto c = check(rv.result, what); !c) {
        return std::unexpected(std::move(c.error()));
    }
    return std::move(rv.value);
}

// Propagates an error out of the enclosing function.
#define RTX_VK_TRY(expr)                                                                           \
    do {                                                                                           \
        if (auto rtxResult_ = (expr); !rtxResult_) {                                               \
            return std::unexpected(std::move(rtxResult_.error()));                                 \
        }                                                                                          \
    } while (false)

// Assigns the value of an expected to `lhs` (an existing lvalue or a declaration such as
// `auto x` / `const vk::Fence f`) or propagates its error. One use per source line.
#define RTX_VK_CONCAT_IMPL(a, b) a##b
#define RTX_VK_CONCAT(a, b) RTX_VK_CONCAT_IMPL(a, b)
#define RTX_VK_ASSIGN(lhs, expr)                                                                   \
    auto RTX_VK_CONCAT(rtxValue_, __LINE__) = (expr);                                              \
    if (!RTX_VK_CONCAT(rtxValue_, __LINE__)) {                                                     \
        return std::unexpected(std::move(RTX_VK_CONCAT(rtxValue_, __LINE__).error()));             \
    }                                                                                              \
    lhs = std::move(*RTX_VK_CONCAT(rtxValue_, __LINE__))  // NOLINT(bugprone-macro-parentheses)

// ---- buffers -----------------------------------------------------------------------------------

// A VMA-backed buffer. Move-only; destroy() must be called (by the owner's destructor) before
// the allocator goes away.
struct Buffer {
    vk::Buffer handle;
    VmaAllocation allocation{nullptr};
    void* mapped{nullptr};         // persistently mapped pointer (host-visible only)
    vk::DeviceAddress address{0};  // valid when created with eShaderDeviceAddress
    vk::DeviceSize size{0};

    Buffer() = default;
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    Buffer(Buffer&& other) noexcept { *this = std::move(other); }
    Buffer& operator=(Buffer&& other) noexcept {
        if (this != &other) {
            handle = std::exchange(other.handle, vk::Buffer{});
            allocation = std::exchange(other.allocation, nullptr);
            mapped = std::exchange(other.mapped, nullptr);
            address = std::exchange(other.address, 0);
            size = std::exchange(other.size, 0);
        }
        return *this;
    }
    ~Buffer() = default;  // the owner calls destroy(allocator)

    [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(handle); }

    void destroy(VmaAllocator allocator) noexcept {
        if (handle) {
            vmaDestroyBuffer(allocator, handle, allocation);
        }
        handle = vk::Buffer{};
        allocation = nullptr;
        mapped = nullptr;
        address = 0;
        size = 0;
    }
};

struct BufferDesc {
    vk::DeviceSize size{0};
    vk::BufferUsageFlags usage;
    VmaMemoryUsage memoryUsage{VMA_MEMORY_USAGE_AUTO};
    VmaAllocationCreateFlags allocationFlags{0};
    vk::DeviceSize alignment{0};              // 0: VMA default
    VkMemoryPropertyFlags preferredFlags{0};  // e.g. HOST_CACHED for buffers the CPU reads
};

[[nodiscard]] inline std::expected<Buffer, core::Error>
createBuffer(VmaAllocator allocator, vk::Device device, const Dispatch& d, const BufferDesc& desc,
             std::string_view what) {
    const vk::BufferCreateInfo bufferInfo{{}, desc.size, desc.usage, vk::SharingMode::eExclusive};
    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = desc.memoryUsage;
    allocInfo.flags = desc.allocationFlags;
    allocInfo.preferredFlags = desc.preferredFlags;

    Buffer buffer;
    VkBuffer raw = VK_NULL_HANDLE;
    VmaAllocationInfo info{};
    const auto cBufferInfo = static_cast<VkBufferCreateInfo>(bufferInfo);
    const VkResult r =
        desc.alignment > 0
            ? vmaCreateBufferWithAlignment(allocator, &cBufferInfo, &allocInfo, desc.alignment,
                                           &raw, &buffer.allocation, &info)
            : vmaCreateBuffer(allocator, &cBufferInfo, &allocInfo, &raw, &buffer.allocation, &info);
    RTX_VK_TRY(check(r, what));
    buffer.handle = vk::Buffer{raw};
    buffer.mapped = info.pMappedData;
    buffer.size = desc.size;
    if (desc.usage & vk::BufferUsageFlagBits::eShaderDeviceAddress) {
        buffer.address = device.getBufferAddress(vk::BufferDeviceAddressInfo{buffer.handle}, d);
    }
    return buffer;
}

[[nodiscard]] inline std::expected<void, core::Error>
flushBuffer(VmaAllocator allocator, const Buffer& buffer, std::string_view what) {
    return check(vmaFlushAllocation(allocator, buffer.allocation, 0, VK_WHOLE_SIZE), what);
}

[[nodiscard]] inline std::expected<void, core::Error>
invalidateBuffer(VmaAllocator allocator, const Buffer& buffer, std::string_view what) {
    return check(vmaInvalidateAllocation(allocator, buffer.allocation, 0, VK_WHOLE_SIZE), what);
}

// ---- allocator ---------------------------------------------------------------------------------

[[nodiscard]] inline std::expected<VmaAllocator, core::Error>
createAllocator(const VulkanInstance::Impl& instance, vk::PhysicalDevice physicalDevice,
                vk::Device device, const Dispatch& d, VmaAllocatorCreateFlags flags) {
    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = instance.getInstanceProcAddr;
    functions.vkGetDeviceProcAddr = d.vkGetDeviceProcAddr;

    VmaAllocatorCreateInfo info{};
    info.flags = flags;
    info.instance = instance.instance;
    info.physicalDevice = physicalDevice;
    info.device = device;
    info.vulkanApiVersion = instance.apiVersion;
    info.pVulkanFunctions = &functions;

    VmaAllocator allocator = nullptr;
    RTX_VK_TRY(check(vmaCreateAllocator(&info, &allocator), "vmaCreateAllocator"));
    return allocator;
}

// ---- one-time command submission ----------------------------------------------------------------

[[nodiscard]] inline std::expected<void, core::Error>
oneTimeSubmit(vk::Device device, const Dispatch& d, vk::CommandPool pool, vk::Queue queue,
              const std::function<void(vk::CommandBuffer)>& record) {
    const vk::CommandBufferAllocateInfo allocInfo{pool, vk::CommandBufferLevel::ePrimary, 1};
    vk::CommandBuffer cmd;
    {
        RTX_VK_ASSIGN(auto buffers, unwrap(device.allocateCommandBuffers(allocInfo, d),
                                           "vkAllocateCommandBuffers"));
        cmd = buffers.front();
    }
    RTX_VK_ASSIGN(const vk::Fence fence,
                  unwrap(device.createFence(vk::FenceCreateInfo{}, nullptr, d), "vkCreateFence"));

    const auto cleanup = [&] {
        device.destroyFence(fence, nullptr, d);
        device.freeCommandBuffers(pool, cmd, d);
    };

    auto result = [&]() -> std::expected<void, core::Error> {
        RTX_VK_TRY(check(
            cmd.begin(vk::CommandBufferBeginInfo{vk::CommandBufferUsageFlagBits::eOneTimeSubmit},
                      d),
            "vkBeginCommandBuffer"));
        record(cmd);
        RTX_VK_TRY(check(cmd.end(d), "vkEndCommandBuffer"));
        const vk::CommandBufferSubmitInfo cmdInfo{cmd};
        const vk::SubmitInfo2 submit{{}, {}, cmdInfo, {}};
        RTX_VK_TRY(check(queue.submit2(submit, fence, d), "vkQueueSubmit2"));
        RTX_VK_TRY(check(device.waitForFences(fence, VK_TRUE, UINT64_MAX, d), "vkWaitForFences"));
        return {};
    }();
    cleanup();
    return result;
}

[[nodiscard]] constexpr vk::DeviceSize alignUp(vk::DeviceSize value,
                                               vk::DeviceSize alignment) noexcept {
    return alignment == 0 ? value : (value + alignment - 1) / alignment * alignment;
}

}  // namespace rtx::render::vulkan_common
