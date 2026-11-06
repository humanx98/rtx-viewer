#include "render/render_stats.hpp"

#include <utility>

namespace rtx::render {

RollingStats::RollingStats() : clock_([] { return Clock::now(); }) {}

RollingStats::RollingStats(ClockFn clock) : clock_(std::move(clock)) {}

void RollingStats::addGpuSample(double gpuMs) {
    gpuSamples_.emplace_back(clock_(), gpuMs);
    dirty_ = true;
}

void RollingStats::addFrameTick() {
    frameTicks_.push_back(clock_());
    dirty_ = true;
}

void RollingStats::dropOld(TimePoint now) {
    const TimePoint cutoff = now - kWindow;
    while (!gpuSamples_.empty() && gpuSamples_.front().first < cutoff) {
        gpuSamples_.pop_front();
    }
    while (!frameTicks_.empty() && frameTicks_.front() < cutoff) {
        frameTicks_.pop_front();
    }
}

void RollingStats::refreshIfDue(TimePoint now) {
    if (!dirty_) {
        return;  // no new samples (e.g. while loading): keep the last snapshot
    }
    if (hasRefreshed_ && now - lastRefresh_ < kRefreshInterval) {
        return;
    }
    dropOld(now);

    StatsSnapshot s;
    if (!gpuSamples_.empty()) {
        double sum = 0.0;
        for (const auto& [time, ms] : gpuSamples_) {
            sum += ms;
        }
        s.avgGpuMs = sum / static_cast<double>(gpuSamples_.size());
        s.valid = true;
    }
    if (!frameTicks_.empty()) {
        s.fps = static_cast<double>(frameTicks_.size()) /
                std::chrono::duration<double>(kWindow).count();
        s.valid = true;
    }
    snapshot_ = s;
    lastRefresh_ = now;
    hasRefreshed_ = true;
    dirty_ = false;
}

StatsSnapshot RollingStats::snapshot() {
    refreshIfDue(clock_());
    return snapshot_;
}

}  // namespace rtx::render
