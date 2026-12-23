#include "render/render_pause.hpp"

#include <catch2/catch_test_macros.hpp>

using rtx::render::Extent2D;
using rtx::render::RenderPause;
using rtx::render::UiActivity;
using namespace std::chrono_literals;

namespace {

constexpr Extent2D kSize{.width = 640, .height = 480};
constexpr Extent2D kOtherSize{.width = 641, .height = 480};

}  // namespace

TEST_CASE("Rendering starts unpaused and traces every frame without waiting", "[pause]") {
    RenderPause pause;
    CHECK_FALSE(pause.paused());
    for (int i = 0; i < 5; ++i) {
        CHECK(pause.takeFrame(kSize));
        CHECK(pause.nextWait(UiActivity::Idle) == 0ms);
    }
}

TEST_CASE("No frame is traced while paused", "[pause]") {
    RenderPause pause;
    CHECK(pause.takeFrame(kSize));
    pause.setPaused(true);
    CHECK_FALSE(pause.takeFrame(kSize));
    CHECK_FALSE(pause.takeFrame(kSize));
    CHECK(pause.framesWhilePaused() == 0);

    pause.setPaused(false);
    CHECK(pause.takeFrame(kSize));
    CHECK(pause.takeFrame(kSize));
}

TEST_CASE("An outdated picture is traced once while paused", "[pause]") {
    RenderPause pause;
    CHECK(pause.takeFrame(kSize));
    pause.setPaused(true);

    pause.invalidate();
    pause.invalidate();
    CHECK(pause.takeFrame(kSize));
    CHECK_FALSE(pause.takeFrame(kSize));

    CHECK(pause.takeFrame(kOtherSize));
    CHECK_FALSE(pause.takeFrame(kOtherSize));
    CHECK(pause.framesWhilePaused() == 2);

    // A new pause counts from zero.
    pause.setPaused(false);
    pause.setPaused(true);
    CHECK(pause.framesWhilePaused() == 0);
    CHECK_FALSE(pause.takeFrame(kOtherSize));
}

TEST_CASE("A pause before the first frame still gives a picture", "[pause]") {
    RenderPause pause;
    pause.setPaused(true);
    CHECK(pause.takeFrame(kSize));
    CHECK_FALSE(pause.takeFrame(kSize));
}

TEST_CASE("While paused the loop waits, except shortly after input", "[pause]") {
    RenderPause pause;
    pause.setPaused(true);
    const auto skipFramesAfterInput = [&] {
        for (int i = 0; i < RenderPause::kFramesAfterInput; ++i) {
            CHECK(pause.nextWait(UiActivity::Idle) == 0ms);
        }
    };
    skipFramesAfterInput();  // the click on the button
    CHECK(pause.nextWait(UiActivity::Idle) == RenderPause::kIdleWait);
    CHECK(pause.nextWait(UiActivity::Idle) == RenderPause::kIdleWait);

    pause.inputArrived();
    skipFramesAfterInput();
    CHECK(pause.nextWait(UiActivity::Idle) == RenderPause::kIdleWait);
    CHECK(pause.nextWait(UiActivity::Progress) == RenderPause::kProgressWait);
    CHECK(pause.nextWait(UiActivity::Busy) == 0ms);

    pause.setPaused(false);
    for (int i = 0; i < 2 * RenderPause::kFramesAfterInput; ++i) {
        CHECK(pause.nextWait(UiActivity::Idle) == 0ms);
    }
}
