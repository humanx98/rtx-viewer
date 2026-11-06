#pragma once

#include <chrono>
#include <deque>
#include <functional>

namespace rtx::render {

struct StatsSnapshot {
    double avgGpuMs{0.0};  // average GPU trace time over the window
    double fps{0.0};       // application frames per second over the window
    bool valid{false};     // false until the first sample
};

// Rolling statistics for the Stats panel: GPU trace time averaged over the last 0.5 s and the
// frame rate over the same window; the snapshot refreshes at most every 0.25 s (>= 4 Hz).
// The clock is injectable for unit tests.
class RollingStats {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    using ClockFn = std::function<TimePoint()>;

    static constexpr std::chrono::milliseconds kWindow{500};
    static constexpr std::chrono::milliseconds kRefreshInterval{250};

    RollingStats();
    explicit RollingStats(ClockFn clock);

    void addGpuSample(double gpuMs);
    void addFrameTick();

    // Latest snapshot; recomputed at most every kRefreshInterval. Without new samples the last
    // snapshot is kept unchanged.
    [[nodiscard]] StatsSnapshot snapshot();

private:
    void refreshIfDue(TimePoint now);
    void dropOld(TimePoint now);

    ClockFn clock_;
    std::deque<std::pair<TimePoint, double>> gpuSamples_;
    std::deque<TimePoint> frameTicks_;
    StatsSnapshot snapshot_;
    TimePoint lastRefresh_{};
    bool hasRefreshed_{false};
    bool dirty_{false};
};

}  // namespace rtx::render
