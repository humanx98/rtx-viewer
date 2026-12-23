#pragma once

#include "render/renderer.hpp"

#include <chrono>
#include <cstdint>

namespace rtx::render {

// What the window has to show besides the paused picture.
enum class UiActivity : std::uint8_t {
    Idle,      // nothing changes by itself
    Progress,  // something shows progress: loading, recording, recognition, a download
    Busy,      // the main loop has work to do in the next frame
};

// Pausing the renderer: whether a UI frame traces one, and how long the main loop may wait for
// window events before the next UI frame. See specs/009-pause-rendering/spec.md.
class RenderPause {
public:
    static constexpr std::chrono::milliseconds kIdleWait{250};
    static constexpr std::chrono::milliseconds kProgressWait{33};
    // UI frames drawn without waiting after input: the UI needs more than one to react to it.
    static constexpr int kFramesAfterInput = 3;

    [[nodiscard]] bool paused() const noexcept { return paused_; }
    void setPaused(bool paused);

    // The picture is lost or does not show the current scene: the next frame is traced even when
    // paused.
    void invalidate() noexcept { outdated_ = true; }
    // Call once per UI frame that could trace one of `extent`; true: trace it.
    [[nodiscard]] bool takeFrame(Extent2D extent);
    // Frames traced since the pause began.
    [[nodiscard]] std::uint32_t framesWhilePaused() const noexcept { return framesWhilePaused_; }

    // Call once per UI frame: the longest time to wait for window events before it. Zero: do not
    // wait.
    [[nodiscard]] std::chrono::milliseconds nextWait(UiActivity activity);
    // The wait ended because of a window event.
    void inputArrived() noexcept { framesWithoutWait_ = kFramesAfterInput; }

private:
    bool paused_{false};
    bool outdated_{true};
    Extent2D extent_;  // of the last traced frame
    std::uint32_t framesWhilePaused_{0};
    int framesWithoutWait_{0};
};

}  // namespace rtx::render
