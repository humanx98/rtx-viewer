#pragma once

#include "core/error.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/imported_frame.hpp"
#include "render/vulkan_common/vk_internal.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>

namespace rtx::render::vulkan_common {

// GPU-side mirror of shaders/rt_normals/rt_common.glsl `RtFrameUniforms` (std140). Shared by
// the raygen, closest-hit and miss stages; the only descriptor of the pipeline.
struct RtFrameUniforms {
    glm::mat4 viewInverse;
    glm::mat4 projInverse;
    std::uint64_t tlasAddress;
    std::uint64_t outputAddress;
    std::uint64_t objectsAddress;
    std::uint32_t width;
    std::uint32_t height;
    glm::vec4 backgroundColor;
};
static_assert(offsetof(RtFrameUniforms, projInverse) == 64);
static_assert(offsetof(RtFrameUniforms, tlasAddress) == 128);
static_assert(offsetof(RtFrameUniforms, outputAddress) == 136);
static_assert(offsetof(RtFrameUniforms, objectsAddress) == 144);
static_assert(offsetof(RtFrameUniforms, width) == 152);
static_assert(offsetof(RtFrameUniforms, backgroundColor) == 160);
static_assert(sizeof(RtFrameUniforms) == 176);

// Per-frame targets of the ray tracing backend: the RGBA32F output buffer (device local), the
// host-visible readback buffer, the uniform buffer, and the timestamp query pool.
class FrameTargets {
public:
    struct Context {
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        VmaAllocator allocator{nullptr};
    };

    FrameTargets() = default;
    FrameTargets(const FrameTargets&) = delete;
    FrameTargets& operator=(const FrameTargets&) = delete;
    FrameTargets(FrameTargets&&) = delete;
    FrameTargets& operator=(FrameTargets&&) = delete;
    ~FrameTargets();

    [[nodiscard]] std::expected<void, core::Error> create(const Context& context);
    void destroy();

    // (Re)creates the output and readback buffers for `extent`. Caller guarantees GPU idle.
    [[nodiscard]] std::expected<void, core::Error> ensureExtent(Extent2D extent);

    // GPU frame path: the renderer writes an imported slot instead of its own output.
    void attach(const ImportedFrame* imported) noexcept { imported_ = imported; }
    void detach() noexcept { imported_ = nullptr; }
    [[nodiscard]] bool attached() const noexcept { return imported_ != nullptr; }
    [[nodiscard]] const ImportedFrame* imported() const noexcept { return imported_; }

    [[nodiscard]] const Buffer& output() const noexcept { return output_; }
    [[nodiscard]] const Buffer& readback() const noexcept { return readback_; }
    [[nodiscard]] const Buffer& uniforms() const noexcept { return uniforms_; }
    [[nodiscard]] vk::QueryPool queryPool() const noexcept { return queryPool_; }
    [[nodiscard]] Extent2D extent() const noexcept { return extent_; }

private:
    Context ctx_;
    Buffer output_;
    Buffer readback_;
    Buffer uniforms_;
    vk::QueryPool queryPool_;
    Extent2D extent_{};
    const ImportedFrame* imported_{nullptr};
};

}  // namespace rtx::render::vulkan_common
