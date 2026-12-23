#include "app/frame_path.hpp"

#include "core/log.hpp"

#include <chrono>
#include <cstdlib>
#include <format>
#include <utility>

namespace rtx::app {

namespace {

constexpr render::Extent2D kProbeExtent{.width = 32, .height = 32};
constexpr std::chrono::milliseconds kProbeTimeout{1000};

}  // namespace

FramePathController::FramePathController(render::FramePathOptions options)
    : options_(options), user_(render::initialUserState(options)) {
#ifdef RTX_DEBUG_BUILD
    if (const char* env = std::getenv("RTX_VIEWER_INTEROP_FAIL"); env != nullptr) {
        injectedFailure_ = env;
    }
#endif
    decide();
}

std::string FramePathController::probe(render::Renderer& renderer, viewport::Viewport& viewport,
                                       const render::CameraData& camera, render::HandleKind kind,
                                       bool withSemaphore) {
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed = [&] {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
    };
    const auto cleanup = [&] {
        renderer.detachSharedFrame();
        viewport.destroySharedFrames();
    };
    if ((injectedFailure_ == "buffer" && !withSemaphore) ||
        (injectedFailure_ == "semaphore" && withSemaphore)) {
        return "check failed: injected by RTX_VIEWER_INTEROP_FAIL";
    }

    auto frames = viewport.createSharedFrames(kProbeExtent, 1, withSemaphore, kind);
    if (!frames) {
        viewport.destroySharedFrames();
        return "setup failed: " + frames.error().message;
    }
    if (auto attached = renderer.attachSharedFrame(*frames); !attached) {
        viewport.destroySharedFrames();
        return "setup failed: " + attached.error().message;
    }
    // Reference through the CPU path, then the same frame through the shared path.
    auto reference = renderer.render(camera, kProbeExtent, nullptr);
    if (!reference) {
        cleanup();
        return "check failed: reference render: " + reference.error().message;
    }
    const std::vector<glm::vec4> expected{reference->frame.pixels.begin(),
                                          reference->frame.pixels.end()};
    const render::FrameSync sync{
        .frameNumber = 1, .slot = 0, .gpuSync = withSemaphore, .pipelined = false};
    if (auto shared = renderer.render(camera, kProbeExtent, &sync); !shared) {
        cleanup();
        return "check failed: " + shared.error().message;
    }
    if (withSemaphore &&
        !viewport.waitRenderDone(1, kProbeTimeout - std::min(kProbeTimeout, elapsed()))) {
        cleanup();
        return "timeout";
    }
    auto got = viewport.readbackSharedFrame(0);
    if (!got) {
        cleanup();
        return "check failed: readback: " + got.error().message;
    }
    cleanup();
    if (got->size() != expected.size()) {
        return "check failed: size mismatch";
    }
    std::size_t differ = 0;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if ((*got)[i] != expected[i]) {  // exact float comparison: same bits expected
            ++differ;
        }
    }
    if (differ > 0) {
        return std::format("check failed: {} texels differ", differ);
    }
    if (elapsed() > kProbeTimeout) {
        return "timeout";
    }
    return {};
}

void FramePathController::selfCheck(render::Renderer& renderer, viewport::Viewport& viewport,
                                    const render::CameraData& camera) {
    render::InteropAvailability result;
    const viewport::Viewport::InteropSupport support = viewport.interopSupport();
    if (!support.exportMemory) {
        result.buffer = {.available = false, .reason = "unsupported: " + support.reason};
    } else {
        std::string lastFailure;
        for (const render::HandleKind kind : render::platformHandleKinds()) {
            lastFailure = probe(renderer, viewport, camera, kind, false);
            core::logInfo("interop check: shared buffer via {}: {}", render::handleKindName(kind),
                          lastFailure.empty() ? "ok" : lastFailure);
            if (lastFailure.empty()) {
                result.buffer = {.available = true, .reason = {}};
                result.bufferVia = render::handleKindName(kind);
                kind_ = kind;
                break;
            }
        }
        if (!result.buffer.available) {
            result.buffer = {.available = false, .reason = lastFailure};
        }
    }
    if (!result.buffer.available) {
        result.semaphore = {.available = false, .reason = std::string{render::kReasonNeedsBuffer}};
    } else if (!support.exportSemaphores) {
        result.semaphore = {.available = false, .reason = "unsupported: " + support.reason};
    } else {
        const std::string failure = probe(renderer, viewport, camera, kind_, true);
        core::logInfo("interop check: shared semaphore: {}", failure.empty() ? "ok" : failure);
        result.semaphore = {.available = failure.empty(), .reason = failure};
    }
    result.pipeline =
        result.semaphore.available
            ? render::LevelAvailability{.available = true, .reason = {}}
            : render::LevelAvailability{.available = false,
                                        .reason = std::string{render::kReasonNeedsSemaphore}};
    availability_ = result;
}

void FramePathController::decide() {
    config_ = render::decideFramePath(sameGpu_, availability_, user_, options_);
}

void FramePathController::logDecision() {
    if (config_ == lastLogged_) {
        return;
    }
    lastLogged_ = config_;
    core::logInfo("Frame path: {}", render::describe(config_));
}

void FramePathController::refresh(render::Renderer* renderer, viewport::Viewport& viewport,
                                  const render::CameraData& camera, bool sameGpu,
                                  const std::string& pairKey) {
    detach(renderer, viewport);
    sameGpu_ = sameGpu;
    pairKey_ = pairKey;
    availability_ = {};
    if (renderer != nullptr && sameGpu) {
        if (const auto cached = cache_.find(pairKey); cached != cache_.end()) {
            availability_ = cached->second;
        } else {
            selfCheck(*renderer, viewport, camera);
            cache_[pairKey] = availability_;
        }
    } else if (!sameGpu) {
        const std::string reason{render::kReasonDifferentGpus};
        availability_.buffer = {.available = false, .reason = reason};
        availability_.semaphore = {.available = false, .reason = reason};
        availability_.pipeline = {.available = false, .reason = reason};
    }
    decide();
    logDecision();
}

void FramePathController::setUserState(const render::InteropUserState& state) {
    user_ = state;
    decide();
    logDecision();
}

std::expected<void, core::Error> FramePathController::attach(render::Renderer& renderer,
                                                             viewport::Viewport& viewport,
                                                             render::Extent2D extent) {
    drain(&renderer, viewport);
    renderer.detachSharedFrame();
    auto frames =
        viewport.createSharedFrames(extent, config_.framesInFlight, config_.gpuSync, kind_);
    if (!frames) {
        viewport.destroySharedFrames();
        return std::unexpected(frames.error());
    }
    if (auto attached = renderer.attachSharedFrame(*frames); !attached) {
        viewport.destroySharedFrames();
        return attached;
    }
    attached_ = true;
    attachedExtent_ = extent;
    attachedSlots_ = config_.framesInFlight;
    attachedSemaphores_ = config_.gpuSync;
    frameCounter_ = 0;
    pending_.reset();
    return {};
}

void FramePathController::drain(render::Renderer* renderer, viewport::Viewport& viewport) {
    if (pending_) {
        (void)viewport.waitRenderDone(pending_->frameNumber, kProbeTimeout);
        pending_.reset();
    }
    viewport.waitForFrameReads();
    (void)renderer;
}

void FramePathController::detach(render::Renderer* renderer, viewport::Viewport& viewport) {
    drain(renderer, viewport);
    if (renderer != nullptr) {
        renderer->detachSharedFrame();
    }
    viewport.destroySharedFrames();
    attached_ = false;
    attachedExtent_ = {};
    pending_.reset();
}

FramePathController::Plan FramePathController::plan(render::Renderer& renderer,
                                                    viewport::Viewport& viewport,
                                                    render::Extent2D extent) {
    Plan result;
    if (!config_.onGpu) {
        if (attached_) {
            detach(&renderer, viewport);
        }
        return result;
    }
    const bool stale = !attached_ || attachedExtent_ != extent ||
                       attachedSlots_ != config_.framesInFlight ||
                       attachedSemaphores_ != config_.gpuSync;
    if (stale) {
        if (auto r = attach(renderer, viewport, extent); !r) {
            onRuntimeFailure(renderer, viewport, r.error().message);
            return result;
        }
    }
    result.onGpu = true;
    ++frameCounter_;
    if (injectedFailure_ == "runtime" && frameCounter_ == 100) {
        injectedFailure_.clear();
        onRuntimeFailure(renderer, viewport, "injected by RTX_VIEWER_INTEROP_FAIL");
        return Plan{};
    }
    result.sync = render::FrameSync{
        .frameNumber = frameCounter_,
        .slot = static_cast<std::uint32_t>(frameCounter_ % config_.framesInFlight),
        .gpuSync = config_.gpuSync,
        .pipelined = config_.framesInFlight > 1};
    // One frame in flight: present what we render now; two: present the previous frame.
    result.present = result.sync.pipelined ? pending_ : std::optional{result.sync};
    return result;
}

void FramePathController::rendered(const render::FrameSync& sync) {
    if (sync.pipelined) {
        pending_ = sync;
    }
}

std::optional<render::FrameSync> FramePathController::takePending() {
    return std::exchange(pending_, std::nullopt);
}

void FramePathController::onRuntimeFailure(render::Renderer& renderer, viewport::Viewport& viewport,
                                           const std::string& reason) {
    const std::string text = "failed: " + reason;
    if (config_.framesInFlight > 1) {
        availability_.pipeline = {.available = false, .reason = text};
        core::logWarn("Frame path: frames in flight failed ({}); using one frame", reason);
    } else if (config_.gpuSync) {
        availability_.semaphore = {.available = false, .reason = text};
        availability_.pipeline = {.available = false,
                                  .reason = std::string{render::kReasonNeedsSemaphore}};
        core::logWarn("Frame path: shared semaphore failed ({}); using CPU wait", reason);
    } else {
        availability_.buffer = {.available = false, .reason = text};
        availability_.semaphore = {.available = false,
                                   .reason = std::string{render::kReasonNeedsBuffer}};
        availability_.pipeline = {.available = false,
                                  .reason = std::string{render::kReasonNeedsSemaphore}};
        core::logWarn("Frame path: shared frame buffer failed ({}); using the CPU path", reason);
    }
    cache_[pairKey_] = availability_;
    detach(&renderer, viewport);
    decide();
    logDecision();
}

std::optional<std::string> FramePathController::requiredLevelMissing() const {
    return render::requiredLevelMissing(options_, config_);
}

}  // namespace rtx::app
