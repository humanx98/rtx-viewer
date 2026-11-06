#include "render/render_stats.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <memory>

using Catch::Approx;
using rtx::render::RollingStats;
using namespace std::chrono_literals;

namespace {

struct FakeClock {
    RollingStats::TimePoint now{RollingStats::Clock::time_point{} + 1000s};
    void advance(std::chrono::milliseconds ms) { now += ms; }
};

RollingStats makeStats(const std::shared_ptr<FakeClock>& clock) {
    return RollingStats{[clock] { return clock->now; }};
}

}  // namespace

TEST_CASE("Snapshot is invalid before any sample", "[stats]") {
    auto clock = std::make_shared<FakeClock>();
    RollingStats stats = makeStats(clock);
    CHECK_FALSE(stats.snapshot().valid);
}

TEST_CASE("Average covers samples within the last 0.5 s and drops older ones", "[stats]") {
    auto clock = std::make_shared<FakeClock>();
    RollingStats stats = makeStats(clock);

    stats.addGpuSample(10.0);  // t = 0
    clock->advance(100ms);
    stats.addGpuSample(20.0);  // t = 100 ms
    clock->advance(100ms);
    stats.addGpuSample(30.0);  // t = 200 ms

    auto s = stats.snapshot();
    REQUIRE(s.valid);
    CHECK(s.avgGpuMs == Approx(20.0));

    clock->advance(400ms);  // t = 600 ms: the first sample (t = 0) is older than 0.5 s
    stats.addGpuSample(40.0);
    s = stats.snapshot();
    CHECK(s.avgGpuMs == Approx((20.0 + 30.0 + 40.0) / 3.0));
}

TEST_CASE("Snapshot refreshes at most every 0.25 s", "[stats]") {
    auto clock = std::make_shared<FakeClock>();
    RollingStats stats = makeStats(clock);

    stats.addGpuSample(10.0);
    CHECK(stats.snapshot().avgGpuMs == Approx(10.0));

    clock->advance(100ms);
    stats.addGpuSample(30.0);
    CHECK(stats.snapshot().avgGpuMs == Approx(10.0));  // not yet due

    clock->advance(150ms);  // 250 ms since the last refresh
    stats.addGpuSample(50.0);
    CHECK(stats.snapshot().avgGpuMs == Approx(30.0));
}

TEST_CASE("FPS equals frame ticks in the window divided by the window length", "[stats]") {
    auto clock = std::make_shared<FakeClock>();
    RollingStats stats = makeStats(clock);
    for (int i = 0; i < 30; ++i) {
        stats.addFrameTick();
        clock->advance(10ms);  // 30 ticks over 300 ms
    }
    clock->advance(200ms);  // all ticks still within the last 500 ms? last tick at 290 ms, now 500
    stats.addFrameTick();   // 31st tick at t = 500 ms; first tick (t = 0) is exactly at cutoff
    const auto s = stats.snapshot();
    REQUIRE(s.valid);
    CHECK(s.fps == Approx(31.0 / 0.5).epsilon(0.05));
}

TEST_CASE("Without new samples the last snapshot is kept", "[stats]") {
    auto clock = std::make_shared<FakeClock>();
    RollingStats stats = makeStats(clock);
    stats.addGpuSample(12.5);
    stats.addFrameTick();
    const auto first = stats.snapshot();
    REQUIRE(first.valid);

    clock->advance(5s);  // loading: nothing added for a long time
    const auto later = stats.snapshot();
    CHECK(later.valid);
    CHECK(later.avgGpuMs == Approx(first.avgGpuMs));
    CHECK(later.fps == Approx(first.fps));
}
