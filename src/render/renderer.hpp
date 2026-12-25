#pragma once

#include "core/error.hpp"
#include "core/native_handle.hpp"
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

// `shift`: where the target of the camera is across the picture, see OrbitCamera::projection().
[[nodiscard]] inline CameraData makeCameraData(const scene::OrbitCamera& camera, float aspect,
                                               float shift = 0.0F) {
    return CameraData{.viewInverse = glm::inverse(camera.view()),
                      .projInverse = glm::inverse(camera.projection(aspect, shift))};
}

// One appearance of a mesh that was added with Renderer::addMesh().
struct MeshInstance {
    scene::InstanceId id;
    scene::MeshId mesh;
    glm::mat4 placement{1.0F};
};

// The RGBA32F frame: width * height texels, row-major, top row first; RGB in [0, 1] for hits,
// (0.1, 0.1, 0.1) background; alpha = 1.0. Valid until the next render, change of the scene or
// destruction of the renderer that produced it.
struct FrameView {
    Extent2D extent;
    std::span<const glm::vec4> pixels;
};

// GPU frame path (feature 005): the viewport exports its frame memory and two timeline
// semaphores as native handles (file descriptors on Linux, Win32 handles on Windows); a renderer
// imports them and writes the frame in place.
enum class HandleKind : std::uint8_t { OpaqueFd, DmaBuf, OpaqueWin32 };

struct SharedFrameHandle {
    core::NativeHandle memory;  // owned by the receiver of attachSharedFrame
    HandleKind kind{HandleKind::OpaqueFd};
    std::uint64_t bytes{0};
    Extent2D extent;
    std::uint32_t slot{0};
    core::NativeHandle renderDone;  // timeline semaphores; empty when the shared semaphore is off
    core::NativeHandle readDone;
};

// How one render() call takes part in the GPU path.
struct FrameSync {
    std::uint64_t frameNumber{0};  // monotonically increasing per shared-frame generation
    std::uint32_t slot{0};
    bool gpuSync{false};    // wait readDone >= frameNumber-1, signal renderDone = frameNumber
    bool pipelined{false};  // no CPU wait for completion; gpuTimeMs is the previous frame's
};

struct RenderResult {
    FrameView frame;        // empty pixels when onGpu
    double gpuTimeMs{0.0};  // GPU time of the ray dispatch only (timestamp queries)
    bool onGpu{false};
    std::uint32_t slot{0};
    std::uint64_t frameNumber{0};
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

    // The scene (specs/010-scene-commands/contracts/renderer.md). These calls wait for the
    // outstanding frame first and invalidate any previous FrameView. Their one-time work (uploads,
    // acceleration structure builds) is never part of RenderResult::gpuTimeMs. When a call fails,
    // meshes and instances are as before it; an unknown id is a failure.

    // Uploads the geometry and builds its bottom-level structure. Shows nothing by itself.
    [[nodiscard]] virtual std::expected<void, core::Error>
    addMesh(scene::MeshId id, std::shared_ptr<const scene::Mesh> mesh) = 0;
    // Removes the mesh and its instances and frees the geometry.
    [[nodiscard]] virtual std::expected<void, core::Error> removeMesh(scene::MeshId id) = 0;
    // The rest builds only the top-level structure and never touches geometry. Instances are kept
    // in the order of their ids. All of `instances` are added or none.
    [[nodiscard]] virtual std::expected<void, core::Error>
    addInstances(std::span<const MeshInstance> instances) = 0;
    // These in place of all present ones; may be empty. For many changes at once.
    [[nodiscard]] virtual std::expected<void, core::Error>
    setInstances(std::span<const MeshInstance> instances) = 0;
    [[nodiscard]] virtual std::expected<void, core::Error> removeInstance(scene::InstanceId id) = 0;
    [[nodiscard]] virtual std::expected<void, core::Error>
    setPlacement(scene::InstanceId id, const glm::mat4& placement) = 0;

    // Renders one frame of `extent` pixels from `camera`. With `sync == nullptr` (CPU path):
    // waits until the RGBA32F result is in CPU-visible memory and returns a view of it. With
    // `sync`: writes shared slot `sync->slot` (see FrameSync) and returns onGpu = true with
    // empty pixels. Either way gpuTimeMs is the GPU time of the trace dispatch only.
    [[nodiscard]] virtual std::expected<RenderResult, core::Error>
    render(const CameraData& camera, Extent2D extent, const FrameSync* sync) = 0;
    [[nodiscard]] std::expected<RenderResult, core::Error> render(const CameraData& camera,
                                                                  Extent2D extent) {
        return render(camera, extent, nullptr);
    }

    // Imports the shared frame slots (memory, and the timelines when their handles are
    // valid), taking ownership of the handles. Replaces a previous attachment. On failure the
    // renderer stays on the CPU path. Error{Interop, "<step> failed: <reason>"}.
    [[nodiscard]] virtual std::expected<void, core::Error>
    attachSharedFrame(std::span<const SharedFrameHandle> slots) = 0;
    // Releases the imports (after waiting for the renderer's own work); back on the CPU path.
    // Must precede the viewport destroying the frames.
    virtual void detachSharedFrame() = 0;
};

}  // namespace rtx::render
