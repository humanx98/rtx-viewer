#pragma once

#include "core/error.hpp"
#include "render/renderer.hpp"

#include <expected>
#include <string_view>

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

    // Name of the GPU used for presentation (for diagnostics).
    [[nodiscard]] virtual std::string_view presentDeviceName() const = 0;
};

}  // namespace rtx::viewport
