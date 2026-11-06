#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "scene/camera.hpp"
#include "scene/mesh.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string_view>

// Backend-neutral rendering interface. No GPU API types may appear here (constitution,
// Principle II). See specs/001-vulkan-rt-obj-viewer/contracts/renderer.md.

namespace rtx::render {

struct Extent2D {
    std::uint32_t width{0};
    std::uint32_t height{0};

    [[nodiscard]] constexpr bool operator==(const Extent2D&) const noexcept = default;
    [[nodiscard]] constexpr std::size_t pixelCount() const noexcept {
        return static_cast<std::size_t>(width) * height;
    }
};

struct CameraData {
    glm::mat4 viewInverse{1.0F};
    glm::mat4 projInverse{1.0F};
};

[[nodiscard]] inline CameraData makeCameraData(const scene::OrbitCamera& camera, float aspect) {
    return CameraData{.viewInverse = glm::inverse(camera.view()),
                      .projInverse = glm::inverse(camera.projection(aspect))};
}

// The RGBA32F frame: width * height texels, row-major, top row first; RGB in [0, 1] for hits,
// (0.1, 0.1, 0.1) background; alpha = 1.0. Valid until the next render / addObject / destruction
// of the renderer that produced it.
struct FrameView {
    Extent2D extent;
    std::span<const glm::vec4> pixels;
};

struct RenderResult {
    FrameView frame;
    double gpuTimeMs{0.0};  // GPU time of the ray dispatch only (timestamp queries)
};

class Renderer {
public:
    Renderer() = default;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;
    Renderer& operator=(Renderer&&) = delete;
    virtual ~Renderer() = default;

    // Display name used in the Stats panel, e.g. "Vulkan RT pipeline".
    [[nodiscard]] virtual std::string_view name() const = 0;

    // The device this renderer runs on (as evaluated by device selection).
    [[nodiscard]] virtual const DeviceInfo& device() const = 0;

    // Uploads the mesh and makes the object part of the rendered scene with the given placement.
    // One-time work (uploads, acceleration structure builds) happens here and is never included
    // in RenderResult::gpuTimeMs. Invalidates any previous FrameView.
    [[nodiscard]] virtual std::expected<void, core::Error>
    addObject(scene::ObjectId id, std::shared_ptr<const scene::Mesh> mesh,
              const glm::mat4& placement) = 0;

    // Renders one frame of `extent` pixels from `camera`, waits until the RGBA32F result is in
    // CPU-visible memory, and returns a view of it plus the GPU time of the trace dispatch.
    [[nodiscard]] virtual std::expected<RenderResult, core::Error> render(const CameraData& camera,
                                                                          Extent2D extent) = 0;
};

}  // namespace rtx::render
