#include "render/render_pause.hpp"

namespace rtx::render {

void RenderPause::setPaused(bool paused) {
    if (paused == paused_) {
        return;
    }
    paused_ = paused;
    framesWithoutWait_ = kFramesAfterInput;
    if (paused) {
        framesWhilePaused_ = 0;
    }
}

bool RenderPause::takeFrame(Extent2D extent) {
    if (paused_) {
        if (!outdated_ && extent == extent_) {
            return false;
        }
        ++framesWhilePaused_;
    }
    outdated_ = false;
    extent_ = extent;
    return true;
}

std::chrono::milliseconds RenderPause::nextWait(UiActivity activity) {
    if (!paused_ || activity == UiActivity::Busy) {
        return std::chrono::milliseconds::zero();
    }
    if (framesWithoutWait_ > 0) {
        --framesWithoutWait_;
        return std::chrono::milliseconds::zero();
    }
    return activity == UiActivity::Progress ? kProgressWait : kIdleWait;
}

}  // namespace rtx::render
