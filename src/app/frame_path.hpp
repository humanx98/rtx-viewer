#pragma once

#include "core/error.hpp"
#include "render/frame_path.hpp"
#include "render/renderer.hpp"
#include "viewport/viewport.hpp"

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>

namespace rtx::app {

// Orchestrates the GPU frame path for the application: run-time self-checks per device pair,
// the decision (pure policy), creating / attaching the shared frames, the per-frame slot and
// frame-number bookkeeping (frames in flight), draining before any change and degrading on
// run-time failures. See specs/005-gpu-frame-path/contracts/interop.md.
class FramePathController {
public:
    explicit FramePathController(render::FramePathOptions options);

    [[nodiscard]] const render::FramePathOptions& options() const noexcept { return options_; }
    [[nodiscard]] const render::FrameConfiguration& configuration() const noexcept {
        return config_;
    }
    [[nodiscard]] const render::InteropAvailability& availability() const noexcept {
        return availability_;
    }
    [[nodiscard]] const render::InteropUserState& userState() const noexcept { return user_; }
    [[nodiscard]] bool sameGpu() const noexcept { return sameGpu_; }

    // New renderer / device pair: runs the self-checks (cached per `pairKey`) and decides.
    // The shared frames are created lazily by plan(). `renderer` may be null (no renderer).
    void refresh(render::Renderer* renderer, viewport::Viewport& viewport,
                 const render::CameraData& camera, bool sameGpu, const std::string& pairKey);

    // The user toggled a checkbox: decide again and re-apply on the next plan().
    void setUserState(const render::InteropUserState& state);

    // Per frame, before rendering: makes the shared frames match `extent` and the configuration
    // (may detach / attach), returns whether this frame renders on the GPU path.
    struct Plan {
        bool onGpu{false};
        render::FrameSync sync;                    // valid when onGpu
        std::optional<render::FrameSync> present;  // the slot to present this frame (GPU path)
    };
    [[nodiscard]] Plan plan(render::Renderer& renderer, viewport::Viewport& viewport,
                            render::Extent2D extent);
    // After a successful render on the GPU path (pipelined: the frame becomes pending).
    void rendered(const render::FrameSync& sync);
    // The rendered frame that waits to be presented (pipelined), if any; the caller presents it.
    [[nodiscard]] std::optional<render::FrameSync> takePending();
    // A render / present failure on the GPU path: drops one level with `failed: <reason>`.
    void onRuntimeFailure(render::Renderer& renderer, viewport::Viewport& viewport,
                          const std::string& reason);

    // Before the renderer is destroyed or the viewport rebuilt: finish pending work, detach,
    // destroy the shared frames. Safe to call repeatedly; `renderer` may be null.
    void detach(render::Renderer* renderer, viewport::Viewport& viewport);

    // Startup check of the required options; nullopt when satisfied.
    [[nodiscard]] std::optional<std::string> requiredLevelMissing() const;

private:
    [[nodiscard]] std::string probe(render::Renderer& renderer, viewport::Viewport& viewport,
                                    const render::CameraData& camera, render::HandleKind kind,
                                    bool withSemaphore);
    void selfCheck(render::Renderer& renderer, viewport::Viewport& viewport,
                   const render::CameraData& camera);
    void decide();
    [[nodiscard]] std::expected<void, core::Error>
    attach(render::Renderer& renderer, viewport::Viewport& viewport, render::Extent2D extent);
    void drain(render::Renderer* renderer, viewport::Viewport& viewport);
    void logDecision();

    render::FramePathOptions options_;
    render::InteropUserState user_;
    render::InteropAvailability availability_;
    render::FrameConfiguration config_;
    render::FrameConfiguration lastLogged_;
    bool sameGpu_{false};
    std::string pairKey_;
    std::map<std::string, render::InteropAvailability> cache_;
    render::HandleKind kind_{render::platformHandleKinds().front()};

    // Debug aid (debug builds): RTX_VIEWER_INTEROP_FAIL=buffer|semaphore|runtime makes the
    // corresponding self-check fail, or injects a runtime failure on the 100th GPU frame.
    std::string injectedFailure_;
    bool attached_{false};
    render::Extent2D attachedExtent_{};
    std::uint32_t attachedSlots_{0};
    bool attachedSemaphores_{false};
    std::uint64_t frameCounter_{0};
    std::optional<render::FrameSync> pending_;  // pipelined frame not yet presented
};

}  // namespace rtx::app
