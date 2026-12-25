#pragma once

#include "core/error.hpp"
#include "render/device_info.hpp"
#include "render/renderer.hpp"

#include <glm/glm.hpp>

#include <chrono>
#include <cstdint>
#include <expected>
#include <string_view>
#include <vector>

// On-screen presentation interface. No GPU API or UI library types may appear here
// (constitution, Principle III). See specs/001-vulkan-rt-obj-viewer/contracts/viewport.md.

namespace rtx::viewport {

class Viewport {
public:
    Viewport() = default;
    Viewport(const Viewport&) = delete;
    Viewport& operator=(const Viewport&) = delete;
    Viewport(Viewport&&) = delete;
    Viewport& operator=(Viewport&&) = delete;
    virtual ~Viewport() = default;

    // False once the user closed the window (or requestClose() was called).
    [[nodiscard]] virtual bool isOpen() const = 0;

    // Asks the window to close; isOpen() returns false from the next event poll on.
    virtual void requestClose() = 0;

    // Waits until a window event arrives, at most `timeout`. Returns true when one arrived. Call it
    // before beginFrame when the window does not have to be redrawn at once.
    virtual bool waitEvents(std::chrono::milliseconds timeout) = 0;

    // Polls window events and starts a UI frame. Returns false when the frame must be skipped
    // (e.g. minimized window); the caller then just loops. When it returns true, endFrame()
    // must be called for this frame.
    [[nodiscard]] virtual bool beginFrame() = 0;

    // Copies an RGBA32F frame into the viewport's own RGBA32F GPU buffer (4 floats per pixel),
    // recreating it when the extent changes. Must be called between beginFrame and endFrame.
    // The data is copied; `frame` may be invalidated afterwards.
    [[nodiscard]] virtual std::expected<void, core::Error>
    uploadFrame(const render::FrameView& frame) = 0;

    // Draws the last uploaded frame at 1:1 pixel size at the cursor position of the current UI
    // window (reserves the space and registers a draw callback). Does nothing if no frame has
    // been uploaded yet.
    virtual void drawFrame() = 0;

    // Renders the UI (including the frame) and presents to the window surface.
    [[nodiscard]] virtual std::expected<void, core::Error> endFrame() = 0;

    // How much larger than at 100 % the UI has to be drawn. Can change while the window is open.
    [[nodiscard]] virtual float uiScale() const = 0;

    // Name of the GPU used for presentation (for diagnostics).
    [[nodiscard]] virtual std::string_view presentDeviceName() const = 0;

    // Devices that can present to this window, evaluated with the presentation requirements
    // (integrated and software devices allowed) plus a surface-support check; a device that
    // cannot present carries the reason "Cannot present to the window". Enumeration order.
    [[nodiscard]] virtual std::vector<render::DeviceCandidate> presentDevices() const = 0;

    // Id of the device presentation currently runs on.
    [[nodiscard]] virtual std::uint32_t presentDeviceId() const = 0;

    // Rebuilds presentation (device, swapchain, UI renderer backend, frame buffers) on
    // `deviceId`. MUST be called outside a frame. The window, its size and the UI context
    // are kept. On failure the previous device is restored and the error returned; if
    // restoring fails too, `fatal` is set and the viewport is unusable.
    struct SetDeviceError {
        core::Error error;
        bool fatal{false};
    };
    [[nodiscard]] virtual std::expected<void, SetDeviceError> setDevice(std::uint32_t deviceId) = 0;

    // True while the window has no area, so that no frame can be drawn. setDevice() would fail.
    [[nodiscard]] virtual bool minimized() const = 0;

    // Whether presentation is synchronised with the display refresh, as last requested; it stays
    // true after setVsync(false) when the surface offers no unsynchronised mode.
    [[nodiscard]] virtual bool vsync() const = 0;
    // The surface offers an unsynchronised mode.
    [[nodiscard]] virtual bool vsyncCanBeOff() const = 0;

    // Requests synchronised or unlimited presentation. May be called inside a frame; takes
    // effect at the next beginFrame. Only the swapchain is recreated.
    virtual void setVsync(bool enabled) = 0;

    // --- GPU frame path (feature 005; specs/005-gpu-frame-path/contracts/frame-path-api.md) ---

    struct InteropSupport {
        bool exportMemory{false};
        bool exportSemaphores{false};
        std::string reason;  // why not, when either is false
    };
    [[nodiscard]] virtual InteropSupport interopSupport() const = 0;

    // Creates `count` (1 or 2) shared RGBA32F frames of `extent` plus the two timelines
    // (exported when `exportSemaphores`), destroying previous ones, and exports one set of
    // handles of `kind`. The receiver owns them.
    [[nodiscard]] virtual std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    createSharedFrames(render::Extent2D extent, std::uint32_t count, bool exportSemaphores,
                       render::HandleKind kind) = 0;
    // A fresh export of the current frames (for a new importer after a renderer switch).
    [[nodiscard]] virtual std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    exportSharedFrames(render::HandleKind kind) = 0;
    // After the renderer detached. Waits for the GPU.
    virtual void destroySharedFrames() = 0;
    // Draws shared slot `slot` this frame. With `gpuSync` the present submit waits
    // renderDone >= frameNumber and signals readDone = frameNumber; without it the frame is
    // complete already and readDone is signalled once the submit's fence completes.
    [[nodiscard]] virtual std::expected<void, core::Error>
    presentSharedFrame(std::uint32_t slot, std::uint64_t frameNumber, bool gpuSync) = 0;
    // CPU wait until every submit that read a shared frame has completed (CPU-wait sync).
    virtual void waitForFrameReads() = 0;
    // CPU wait for renderDone >= frameNumber; false on timeout.
    [[nodiscard]] virtual bool waitRenderDone(std::uint64_t frameNumber,
                                              std::chrono::milliseconds timeout) = 0;
    // Copies shared slot `slot` to the CPU (self-check, frame dump); waits for the GPU.
    [[nodiscard]] virtual std::expected<std::vector<glm::vec4>, core::Error>
    readbackSharedFrame(std::uint32_t slot) = 0;
};

}  // namespace rtx::viewport
