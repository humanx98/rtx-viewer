#pragma once

#include "core/error.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <cstdint>
#include <expected>
#include <vector>

struct ImDrawList;
struct ImDrawCmd;

namespace rtx::viewport::vulkan {

using render::vulkan_common::Buffer;
using render::vulkan_common::Dispatch;

// GPU-side mirror of shaders/viewport/present_frame.frag `ViewportUniforms` (std140).
struct ViewportUniforms {
    std::uint64_t frameAddress;
    std::uint32_t frameWidth;
    std::uint32_t frameHeight;
    std::int32_t panelOriginX;
    std::int32_t panelOriginY;
    std::uint32_t srgbCompensate;
    std::uint32_t pad0;
};
static_assert(sizeof(ViewportUniforms) == 32);
static_assert(offsetof(ViewportUniforms, frameWidth) == 8);
static_assert(offsetof(ViewportUniforms, panelOriginX) == 16);
static_assert(offsetof(ViewportUniforms, srgbCompensate) == 24);

// Receives RGBA32F frames into the Viewport's own GPU buffer and draws them 1:1 inside the
// ImGui "Viewport" panel with the present_frame pipeline (own uniform buffer, buffer device
// address; no images, no samplers). Constitution III; research R8.
class FramePresenter {
public:
    struct Context {
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        VmaAllocator allocator{nullptr};
        std::uint32_t framesInFlight{2};
    };

    FramePresenter() = default;
    FramePresenter(const FramePresenter&) = delete;
    FramePresenter& operator=(const FramePresenter&) = delete;
    FramePresenter(FramePresenter&&) = delete;
    FramePresenter& operator=(FramePresenter&&) = delete;
    ~FramePresenter();

    [[nodiscard]] std::expected<void, core::Error> create(const Context& context,
                                                          vk::Format swapchainFormat);
    void destroy();

    // Recreates the pipeline if the swapchain format changed. Caller guarantees GPU idle.
    [[nodiscard]] std::expected<void, core::Error> setSwapchainFormat(vk::Format format);

    // Records the upload of `frame` into the shared frame buffer on `cmd` (before rendering).
    // `frameIndex` selects the staging buffer of the frame in flight. May wait for the device
    // when the frame extent changes.
    [[nodiscard]] std::expected<void, core::Error>
    upload(vk::CommandBuffer cmd, std::uint32_t frameIndex, const render::FrameView& frame);

    // Inside the ImGui window: reserves the content area and registers the draw callback.
    // `framebufferExtent` is the swapchain size (for the viewport state).
    void draw(std::uint32_t frameIndex, vk::Extent2D framebufferExtent);

    // GPU frame path: draw from a shared slot (by address) instead of the uploaded buffer.
    void setExternalFrame(vk::DeviceAddress address, render::Extent2D extent) noexcept {
        externalAddress_ = address;
        externalExtent_ = extent;
    }
    void clearExternalFrame() noexcept {
        externalAddress_ = 0;
        externalExtent_ = {};
    }

    [[nodiscard]] bool hasFrame() const noexcept {
        return externalAddress_ != 0 || frameExtent_.pixelCount() > 0;
    }

private:
    static void drawCallback(const ImDrawList* parentList, const ImDrawCmd* cmd);
    void recordDraw(const ImDrawCmd* cmd);

    [[nodiscard]] std::expected<void, core::Error> createPipeline(vk::Format format);
    void destroyPipeline();
    [[nodiscard]] std::expected<void, core::Error> ensureFrameBuffer(render::Extent2D extent);

    struct Slot {
        Buffer staging;
        Buffer uniforms;
        vk::DescriptorSet set;
    };

    Context ctx_;
    vk::DescriptorSetLayout setLayout_;
    vk::DescriptorPool descriptorPool_;
    vk::PipelineLayout pipelineLayout_;
    vk::Pipeline pipeline_;
    vk::ShaderModule vertModule_;
    vk::ShaderModule fragModule_;
    vk::Format pipelineFormat_{vk::Format::eUndefined};

    std::vector<Slot> slots_;
    Buffer frameBuffer_;  // the viewport's own RGBA32F frame (CPU path), device local
    render::Extent2D frameExtent_{};
    vk::DeviceAddress externalAddress_{0};  // GPU path: the shared slot being drawn
    render::Extent2D externalExtent_{};

    // Per-draw state read by the callback.
    std::uint32_t currentFrame_{0};
    vk::Extent2D framebufferExtent_;
    std::int32_t panelOriginX_{0};
    std::int32_t panelOriginY_{0};
    std::int32_t panelRight_{0};
    std::int32_t panelBottom_{0};
};

}  // namespace rtx::viewport::vulkan
