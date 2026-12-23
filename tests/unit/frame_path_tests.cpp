#include "render/frame_path.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using Catch::Matchers::ContainsSubstring;
using rtx::render::decideFramePath;
using rtx::render::describe;
using rtx::render::FramePathOptions;
using rtx::render::initialUserState;
using rtx::render::InteropAvailability;
using rtx::render::InteropUserState;
using rtx::render::parseFramePathOptions;
using rtx::render::requiredLevelMissing;

namespace {

InteropAvailability allAvailable() {
    InteropAvailability a;
    a.buffer = {.available = true, .reason = {}};
    a.semaphore = {.available = true, .reason = {}};
    a.pipeline = {.available = true, .reason = {}};
    a.bufferVia = "opaque fd";
    return a;
}

}  // namespace

TEST_CASE("Same GPU with everything available uses the GPU path with a semaphore", "[framepath]") {
    const auto c = decideFramePath(true, allAvailable(), InteropUserState{}, FramePathOptions{});
    CHECK(c.onGpu);
    CHECK(c.gpuSync);
    CHECK(c.framesInFlight == 1);
    CHECK(c.pathReason.empty());
    CHECK(c.syncReason.empty());
    CHECK(c.pipelineReason == "turned off");
    CHECK(describe(c) == "GPU, sync semaphore, frames in flight 1 (turned off)");
}

TEST_CASE("Different GPUs force the CPU path on every level", "[framepath]") {
    const auto c = decideFramePath(false, allAvailable(), InteropUserState{}, FramePathOptions{});
    CHECK_FALSE(c.onGpu);
    CHECK(c.pathReason == "different GPUs");
    CHECK_FALSE(c.gpuSync);
    CHECK(c.syncReason == "needs shared frame buffer");
    CHECK(c.framesInFlight == 1);
    CHECK(c.pipelineReason == "needs shared semaphore");
    CHECK_THAT(describe(c), ContainsSubstring("CPU (different GPUs)"));
}

TEST_CASE("An unavailable buffer check carries its reason", "[framepath]") {
    auto a = allAvailable();
    a.buffer = {.available = false, .reason = "check failed: 3 texels differ"};
    const auto c = decideFramePath(true, a, InteropUserState{}, FramePathOptions{});
    CHECK_FALSE(c.onGpu);
    CHECK(c.pathReason == "check failed: 3 texels differ");
    CHECK(c.syncReason == "needs shared frame buffer");
}

TEST_CASE("An unavailable semaphore keeps the buffer with a CPU wait", "[framepath]") {
    auto a = allAvailable();
    a.semaphore = {.available = false, .reason = "timeout"};
    a.pipeline = {.available = false, .reason = "needs shared semaphore"};
    const auto c = decideFramePath(true, a, InteropUserState{}, FramePathOptions{});
    CHECK(c.onGpu);
    CHECK_FALSE(c.gpuSync);
    CHECK(c.syncReason == "timeout");
    CHECK(c.framesInFlight == 1);
    CHECK(c.pipelineReason == "needs shared semaphore");
}

TEST_CASE("The user can turn levels off", "[framepath]") {
    const auto off = decideFramePath(true, allAvailable(), InteropUserState{.buffer = false},
                                     FramePathOptions{});
    CHECK_FALSE(off.onGpu);
    CHECK(off.pathReason == "turned off");

    const auto pipelined = decideFramePath(true, allAvailable(), InteropUserState{.pipeline = true},
                                           FramePathOptions{});
    CHECK(pipelined.framesInFlight == 2);
    CHECK(pipelined.pipelineReason.empty());
}

TEST_CASE("Options force levels regardless of availability", "[framepath]") {
    const auto cpu = decideFramePath(
        true, allAvailable(), InteropUserState{},
        FramePathOptions{.path = FramePathOptions::PathOpt::Cpu, .sync = {}, .framesInFlight = {}});
    CHECK_FALSE(cpu.onGpu);
    CHECK(cpu.pathReason == "forced by option");

    const auto one = decideFramePath(true, allAvailable(), InteropUserState{.pipeline = true},
                                     FramePathOptions{.path = {}, .sync = {}, .framesInFlight = 1});
    CHECK(one.framesInFlight == 1);
    CHECK(one.pipelineReason == "forced by option");

    // Precedence: option before different GPUs before availability before the user.
    auto a = allAvailable();
    a.buffer = {.available = false, .reason = "unsupported"};
    const auto c = decideFramePath(
        false, a, InteropUserState{.buffer = false},
        FramePathOptions{.path = FramePathOptions::PathOpt::Cpu, .sync = {}, .framesInFlight = {}});
    CHECK(c.pathReason == "forced by option");
    const auto d = decideFramePath(false, a, InteropUserState{.buffer = false}, FramePathOptions{});
    CHECK(d.pathReason == "different GPUs");
    const auto e = decideFramePath(true, a, InteropUserState{.buffer = false}, FramePathOptions{});
    CHECK(e.pathReason == "unsupported");
}

TEST_CASE("requiredLevelMissing names the option and the reason", "[framepath]") {
    const FramePathOptions gpu{
        .path = FramePathOptions::PathOpt::Gpu, .sync = {}, .framesInFlight = {}};
    const auto c = decideFramePath(false, allAvailable(), InteropUserState{}, gpu);
    CHECK(requiredLevelMissing(gpu, c) == "--frame-path gpu requested but different GPUs");

    auto a = allAvailable();
    a.semaphore = {.available = false, .reason = "setup failed: vkImportSemaphoreFdKHR"};
    const FramePathOptions sem{
        .path = {}, .sync = FramePathOptions::SyncOpt::Semaphore, .framesInFlight = {}};
    const auto s = decideFramePath(true, a, InteropUserState{}, sem);
    CHECK_THAT(*requiredLevelMissing(sem, s),
               ContainsSubstring("--frame-sync semaphore requested but setup failed"));

    const FramePathOptions two{.path = {}, .sync = {}, .framesInFlight = 2};
    const auto t = decideFramePath(true, a, initialUserState(two), two);
    CHECK(requiredLevelMissing(two, t) ==
          "--frames-in-flight 2 requested but needs shared semaphore");

    const auto ok = decideFramePath(true, allAvailable(), initialUserState(two), two);
    CHECK(ok.framesInFlight == 2);
    CHECK_FALSE(requiredLevelMissing(two, ok).has_value());
}

TEST_CASE("parseFramePathOptions accepts the documented values", "[framepath]") {
    const auto o = parseFramePathOptions("auto", "semaphore", "2");
    REQUIRE(o.has_value());
    CHECK(o->path == FramePathOptions::PathOpt::Auto);
    CHECK(o->sync == FramePathOptions::SyncOpt::Semaphore);
    CHECK(o->framesInFlight == 2U);
    CHECK(initialUserState(*o).pipeline);

    const auto defaults = parseFramePathOptions("", "", "");
    REQUIRE(defaults.has_value());
    CHECK_FALSE(defaults->framesInFlight.has_value());
    CHECK(initialUserState(*defaults).buffer);
    CHECK_FALSE(initialUserState(*defaults).pipeline);

    CHECK_FALSE(parseFramePathOptions("fast", "", "").has_value());
    CHECK_THAT(parseFramePathOptions("", "gpu", "").error(), ContainsSubstring("--frame-sync"));
    CHECK_THAT(parseFramePathOptions("", "", "3").error(), ContainsSubstring("--frames-in-flight"));
}

TEST_CASE("The platform offers at least one handle kind, each with a name", "[frame_path]") {
    const auto kinds = rtx::render::platformHandleKinds();
    REQUIRE_FALSE(kinds.empty());
    for (const auto kind : kinds) {
        CHECK(rtx::render::handleKindName(kind) != "unknown");
    }
}
