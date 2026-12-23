// Camera, settings and one history for everything (specs/013-viewer-control).

#include "assistant/command_chat.hpp"
#include "core/path_text.hpp"
#include "fake_mirror.hpp"
#include "fake_viewer.hpp"
#include "operations/scene_operations.hpp"
#include "operations/snapshot_file.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <variant>
#include <vector>

using namespace rtx::operations;
using Catch::Approx;
using rtx::assistant::CommandChat;
using rtx::assistant::plainText;
using rtx::assistant::Reply;
using rtx::core::ErrorCode;
using rtx::scene::FixedView;
using rtx::scene::OrbitCamera;

namespace {

struct Fixture {
    rtx::scene::Scene scene;
    FakeMirror mirror;
    rtx::scene::SceneEditor editor{scene, mirror};
    FakeViewer viewer;
    int loads{0};
    SceneOperations operations{editor, viewer,
                               rtx::scene::ModelCatalog{{.assets = "missing-folder",
                                                         .samples = RTX_TEST_DATA_DIR,
                                                         .sampleNames = {"cube", "lucy"},
                                                         .extensions = {"obj"}}},
                               [this](const rtx::scene::MeshSource&) { ++loads; }};
    std::vector<Reply> replies;
    CommandChat chat{operations, [this](Reply r) { replies.push_back(std::move(r)); }};

    Fixture() { (void)editor.addMesh("lucy", makeTriangle(), kSource, rtx::scene::Undoable::No); }

    std::string ask(std::string_view command) {
        replies.clear();
        chat.run(command);
        operations.update();
        while (operations.loading() && !viewer.waiting) {
            operations.modelLoaded(makeTriangle());
        }
        REQUIRE(replies.size() == 1);
        return (replies[0].error ? "[error] " : "") + plainText(replies[0]);
    }
    std::vector<Step> batch(std::vector<Operation> list) {
        std::vector<Step> result;
        operations.submitBatch(std::move(list), editor.newGroup(),
                               [&](const std::vector<Step>& steps) {
                                   for (const Step& step : steps) {
                                       REQUIRE(step.result);
                                       result.push_back(step);
                                   }
                               });
        operations.update();
        return result;
    }
    void drag(float pixels) {
        const OrbitCamera before = viewer.view;
        rtx::scene::CameraController::update(viewer.view, {.dragDelta = {pixels, 0.0F}}, 0.01F);
        operations.cameraMovedByHand(before);
    }
    void click(const SettingValue& value) {
        const SettingValue before = presentValue(viewer.state, value);
        viewer.set(value);
        operations.settingChangedByHand(before);
    }
};

bool near(const glm::vec3& a, const glm::vec3& b, float eps = 1.0e-3F) {
    return glm::length(a - b) < eps;
}

// A folder that is removed again. The name is random because CTest runs tests at the same time.
struct Folder {
    Folder()
        : path(std::filesystem::temp_directory_path() /
               ("rtx-viewer-snapshot-tests-" + std::to_string(std::random_device{}()))) {}
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    Folder(Folder&&) = delete;
    Folder& operator=(Folder&&) = delete;
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    std::filesystem::path path;
};

}  // namespace

// --- Undo ---

TEST_CASE("Undo takes back the last change, whatever it was", "[viewer][undo]") {
    Fixture f;
    const OrbitCamera start = f.viewer.view;
    (void)f.ask("/move lucy_1 1 0 0");
    (void)f.ask("/camera front");
    (void)f.ask("/set vsync off");
    REQUIRE_FALSE(f.viewer.state.vsync);

    CHECK(f.ask("/undo") == "Undone: VSync changed to off (2 more)");
    CHECK(f.viewer.state.vsync);
    CHECK(f.viewer.view != start);
    CHECK(f.ask("/undo") == "Undone: camera view from the front (1 more)");
    CHECK(f.viewer.view == start);
    CHECK(f.scene.instances()[0].transform.position.x == 1.0F);
    CHECK(f.ask("/undo").starts_with("Undone: "));
    CHECK(f.scene.instances()[0].transform.position.x == 0.0F);
    CHECK(f.ask("/undo").starts_with("[error]"));
}

TEST_CASE("One message is one step also when it changes everything", "[viewer][undo]") {
    Fixture f;
    const OrbitCamera start = f.viewer.view;
    CHECK(f.batch({ChangePosition{.instance = "lucy_1", .value = {1, 0, 0}},
                   ViewFrom{.view = FixedView::Top},
                   ChangeSetting{.setting = Setting::Pause, .value = "on"},
                   SetVisible{.instance = "lucy_1", .visible = false}})
              .size() == 4);
    CHECK(f.editor.undoSteps() == 1);
    CHECK(f.ask("/undo").starts_with("Undone: the 4 changes of one message: "));
    CHECK(f.viewer.view == start);
    CHECK_FALSE(f.viewer.state.paused);
    CHECK(f.scene.instances()[0].visible);
    CHECK(f.scene.instances()[0].transform.position.x == 0.0F);
    CHECK(f.editor.undoSteps() == 0);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Movements by hand are one step until something else changes", "[viewer][undo]") {
    Fixture f;
    const OrbitCamera start = f.viewer.view;
    for (int i = 0; i < 300; ++i) {
        f.drag(3.0F);
    }
    CHECK(f.editor.undoSteps() == 1);
    (void)f.ask("/list");  // reading is no change
    f.drag(3.0F);
    CHECK(f.editor.undoSteps() == 1);

    const OrbitCamera moved = f.viewer.view;
    (void)f.ask("/camera closer");
    f.drag(5.0F);
    CHECK(f.editor.undoSteps() == 3);
    CHECK(f.ask("/undo") == "Undone: camera movement (2 more)");
    CHECK(f.ask("/undo") == "Undone: camera closer (1 more)");
    CHECK(f.viewer.view == moved);

    // After an undo a new movement begins where the camera stands now.
    f.drag(5.0F);
    CHECK(f.editor.undoSteps() == 2);
    CHECK(f.ask("/undo") == "Undone: camera movement (1 more)");
    CHECK(f.viewer.view == moved);
    CHECK(f.ask("/undo") == "Undone: camera movement (0 more)");
    CHECK(f.viewer.view == start);
}

TEST_CASE("Every click in the panel is a step", "[viewer][undo]") {
    Fixture f;
    f.click(PauseValue{.paused = true});
    f.click(VsyncValue{.on = false});
    f.click(VsyncValue{.on = false});  // no change
    f.click(RendererValue{.backend = rtx::render::BackendId::VulkanRayQuery,
                          .device = FakeViewer::kDiscrete});
    CHECK(f.editor.undoSteps() == 3);
    CHECK(f.ask("/undo").starts_with("Undone: Renderer backend changed to "));
    CHECK(f.viewer.state.renderer->backend == rtx::render::BackendId::VulkanRtPipeline);
    CHECK(f.ask("/undo") == "Undone: VSync changed to off (1 more)");
    CHECK(f.ask("/undo") == "Undone: Pause changed to on (0 more)");
}

TEST_CASE("A click during a message does not join it", "[viewer][undo]") {
    Fixture f;
    f.operations.submitBatch({SetVisible{.instance = "lucy_1", .visible = false},
                              AddObject{.model = "cube", .name = {}}},
                             f.editor.newGroup(), [](const std::vector<Step>&) {});
    f.operations.update();
    REQUIRE(f.operations.loading());
    f.click(VsyncValue{.on = false});
    f.drag(5.0F);
    f.operations.modelLoaded(makeTriangle());
    REQUIRE(f.operations.idle());
    CHECK(f.ask("/undo").contains("add"));
    CHECK(f.ask("/undo").starts_with("Undone: camera movement"));
    CHECK(f.ask("/undo").starts_with("Undone: VSync"));
    CHECK_FALSE(f.scene.instances()[0].visible);
    CHECK(f.ask("/undo").contains("lucy_1"));
    CHECK(f.scene.instances()[0].visible);
}

TEST_CASE("A movement while undo loads a file is a step after it", "[viewer][undo]") {
    Fixture f;
    (void)f.ask("/clear");
    const OrbitCamera start = f.viewer.view;
    f.chat.run("/undo");
    f.operations.update();
    REQUIRE(f.operations.loading());
    f.drag(5.0F);
    f.drag(5.0F);
    f.operations.modelLoaded(makeTriangle());
    REQUIRE(f.operations.idle());
    CHECK(f.scene.meshes().size() == 1);
    while (f.editor.undoSteps() > 0) {
        CHECK(f.ask("/undo").starts_with("Undone: camera movement"));
    }
    CHECK(f.viewer.view == start);
}

TEST_CASE("Clear is one step and brings everything back", "[viewer][undo]") {
    Fixture f;
    (void)f.ask("/add mesh cube");
    (void)f.ask("/add instance lucy other");
    (void)f.ask("/move other 0 2 0");
    (void)f.ask("/hide other");
    (void)f.ask("/set vsync off");
    const OrbitCamera camera = f.viewer.view;
    const auto steps = f.editor.undoSteps();
    f.loads = 0;

    CHECK(f.ask("/clear") ==
          "Cleared the scene: 2 meshes with 3 instances. /undo brings everything back.");
    CHECK(f.scene.empty());
    CHECK(f.mirror.meshes.empty());
    CHECK(f.viewer.view == camera);
    CHECK_FALSE(f.viewer.state.vsync);
    CHECK(f.editor.undoSteps() == steps + 1);
    CHECK(f.ask("/clear") == "The scene is empty already.");
    CHECK(f.editor.undoSteps() == steps + 1);

    CHECK(f.ask("/undo").starts_with("Undone: clear the scene: 2 meshes, 3 instances ("));
    CHECK(f.loads == 2);
    CHECK(f.scene.instances().size() == 3);
    CHECK(f.mirror.matches(f.scene));
    const auto other = std::ranges::find(f.scene.instances(), std::string{"other"},
                                         &rtx::scene::SceneInstance::name);
    REQUIRE(other != f.scene.instances().end());
    CHECK_FALSE(other->visible);
    CHECK(other->transform.position.y == 2.0F);
    CHECK(f.editor.undoSteps() == steps);
}

TEST_CASE("A setting that cannot be brought back does not block undo", "[viewer][undo]") {
    Fixture f;
    const OrbitCamera start = f.viewer.view;
    (void)f.ask("/camera top");
    (void)f.ask("/set backend vulkan-rq");
    f.viewer.problem = rtx::core::Error{.code = ErrorCode::Vulkan, .message = "device lost"};
    const std::string answer = f.ask("/undo");
    CHECK(answer.starts_with("[error] This could not be taken back: Renderer backend changed to"));
    CHECK(answer.contains("device lost"));
    CHECK(f.ask("/undo").starts_with("Undone: camera view from above"));
    CHECK(f.viewer.view == start);

    // At another time it is possible: the step stays.
    f.viewer.problem.reset();
    (void)f.ask("/set vsync off");
    f.viewer.problem = rtx::core::Error{.code = ErrorCode::Busy, .message = "minimized"};
    CHECK(f.ask("/undo") == "[error] minimized");
    f.viewer.problem.reset();
    CHECK(f.ask("/undo").starts_with("Undone: VSync"));

    // Together with something that can: the rest is taken back.
    f.batch({ViewFrom{.view = FixedView::Left},
             ChangeSetting{.setting = Setting::Vsync, .value = "off"}});
    f.viewer.problem = rtx::core::Error{.code = ErrorCode::Vulkan, .message = "device lost"};
    const std::string partly = f.ask("/undo");
    CHECK(partly.starts_with("Undone: camera view from the left"));
    CHECK(partly.contains("could not be taken back"));
    CHECK(f.viewer.view == start);
}

TEST_CASE("A setting can take several frames", "[viewer][undo]") {
    Fixture f;
    f.viewer.later = true;
    f.chat.run("/set backend vulkan-rq");
    f.chat.run("/list");
    f.operations.update();
    REQUIRE(f.viewer.waiting);
    CHECK(f.operations.loading());
    CHECK(f.replies.empty());
    f.viewer.set(*f.viewer.waiting);
    f.operations.settingApplied({});
    REQUIRE(f.replies.size() == 1);
    CHECK_FALSE(f.replies[0].error);
    f.operations.update();
    CHECK(f.replies.size() == 2);

    f.chat.run("/undo");
    f.operations.update();
    REQUIRE(f.replies.size() == 2);
    f.viewer.set(*f.viewer.waiting);
    f.operations.settingApplied({});
    REQUIRE(f.replies.size() == 3);
    CHECK(plainText(f.replies[2]).starts_with("Undone: Renderer backend changed to "));
    CHECK(f.viewer.state.renderer->backend == rtx::render::BackendId::VulkanRtPipeline);

    f.chat.run("/set backend vulkan-rq");
    f.operations.update();
    f.operations.settingApplied(rtx::core::makeError(ErrorCode::Vulkan, "no"));
    CHECK(f.replies.back().error);
    CHECK(f.editor.undoSteps() == 0);
}

// --- Settings ---

TEST_CASE("Settings tell value, choices and why something is not possible", "[viewer][settings]") {
    Fixture f;
    f.viewer.state.vsyncCanBeOff = false;
    const std::string all = f.ask("/settings");
    for (const Setting setting : kSettings) {
        CHECK(all.contains(settingTitle(setting)));
        CHECK(parseSetting(settingName(setting)) == setting);
        CHECK(parseSetting(settingTitle(setting)) == setting);
    }
    CHECK(all.contains("no ray tracing"));
    CHECK(all.contains("FPS"));
    CHECK(f.ask("/set vsync off").starts_with("[error] VSync cannot be off: "));
    CHECK(f.ask("/set gpu integrated") ==
          "[error] Renderer GPU cannot be Radeon Graphics: no ray tracing.");
    CHECK(f.ask("/set colour red").starts_with("[error]"));
    CHECK(f.ask("/set vsync perhaps").contains("Possible values: on, off"));
    CHECK(f.editor.undoSteps() == 0);
}

TEST_CASE("Values can be written in several ways", "[viewer][settings]") {
    Fixture f;
    const auto choose = [&](Setting setting, std::string_view text) -> std::string {
        const auto choice =
            findChoice(f.viewer.state, describeSetting(f.viewer.state, setting), text);
        return choice ? choice->value : "?";
    };
    CHECK(choose(Setting::Vsync, "ON") == "on");
    CHECK(choose(Setting::Vsync, "false") == "off");
    CHECK(choose(Setting::FramesInFlight, "2") == "2");
    CHECK(choose(Setting::Backend, "Vulkan RQ") == "vulkan-rq");
    CHECK(choose(Setting::Backend, "vulkan") == "?");  // several
    CHECK(choose(Setting::ViewportGpu, "integrated") == "Radeon Graphics");
    CHECK(choose(Setting::ViewportGpu, "rx") == "Radeon RX");
    CHECK(choose(Setting::ViewportGpu, "radeon") == "?");
    CHECK(choose(Setting::ViewportGpu, "") == "?");
}

TEST_CASE("A setting tells what else is different now", "[viewer][settings]") {
    Fixture f;
    CHECK(f.ask("/set frames-in-flight 2") == "Frames in flight: 2");
    CHECK(f.ask("/set frames-in-flight 2") == "Frames in flight is 2 already.");
    const std::string answer = f.ask("/set shared-buffer off");
    CHECK(answer.starts_with("Shared frame buffer: off\n"));
    CHECK(answer.contains("Because of it, Shared semaphore: off"));
    CHECK(answer.contains("Because of it, Frames in flight: 1"));
    CHECK(f.ask("/set shared-semaphore on").contains("needs shared frame buffer"));
    // One undo: the others follow by themselves.
    CHECK(f.ask("/undo") == "Undone: Shared frame buffer changed to off (1 more)");
    CHECK(f.viewer.state.framePathChoices.buffer);
    CHECK(f.viewer.state.framePathChoices.pipeline);
}

TEST_CASE("Equal GPUs are told apart", "[viewer][settings]") {
    Fixture f;
    f.viewer.state.viewportDevices[0].info.name = "Radeon RX";
    CHECK(f.ask("/set viewport-gpu Radeon RX #0").starts_with("[error]"));  // needs quotes
    CHECK_FALSE(f.ask("/set viewport-gpu \"Radeon RX #0\"").starts_with("[error]"));
    CHECK(f.viewer.state.viewportDevice == 0);
}

TEST_CASE("Without a renderer only the window can be changed", "[viewer][settings]") {
    Fixture f;
    f.viewer.state.renderer.reset();
    CHECK(f.ask("/settings").contains("no renderer is running"));
    CHECK(f.ask("/set backend vulkan-rq").starts_with("[error]"));
    CHECK(f.ask("/set gpu discrete").starts_with("[error]"));
    CHECK(f.ask("/pause").starts_with("[error]"));
    CHECK(f.ask("/set vsync off") == "VSync: off");
}

// --- Camera ---

TEST_CASE("The camera can be put at a point", "[viewer][camera]") {
    OrbitCamera camera;
    camera.reset();
    const auto moved = rtx::scene::placedAt(camera, {3.0F, 1.0F, -2.0F});
    REQUIRE(moved);
    CHECK(near(moved->camera.eye(), {3.0F, 1.0F, -2.0F}));
    CHECK(near(moved->camera.target, camera.target));

    // Straight above: the place is exact, the target gives way.
    const auto above = rtx::scene::placedAt(camera, {0.0F, 5.0F, 0.0F});
    REQUIRE(above);
    CHECK(above->pitchLimited);
    CHECK(near(above->camera.eye(), {0.0F, 5.0F, 0.0F}));

    // At its target: the direction stays.
    const auto inside = rtx::scene::placedAt(camera, camera.target);
    REQUIRE(inside);
    CHECK(inside->targetMoved);
    CHECK(near(inside->camera.eye(), camera.target));
    CHECK(near(inside->camera.forward(), camera.forward()));

    CHECK_FALSE(rtx::scene::placedAt(camera, {NAN, 0.0F, 0.0F}));
    CHECK_FALSE(rtx::scene::placedAt(camera, {1.0e9F, 0.0F, 0.0F}));
}

TEST_CASE("The camera can look at a point", "[viewer][camera]") {
    OrbitCamera camera;
    camera.reset();
    const auto moved = rtx::scene::lookingAt(camera, {1.0F, 0.5F, 0.0F});
    REQUIRE(moved);
    CHECK(near(moved->camera.eye(), camera.eye()));
    CHECK(near(moved->camera.target, {1.0F, 0.5F, 0.0F}));
    CHECK_FALSE(rtx::scene::lookingAt(camera, camera.eye()));
}

TEST_CASE("Orbiting right moves the camera to its right", "[viewer][camera]") {
    OrbitCamera camera;
    camera.reset();
    camera = rtx::scene::viewedFrom(camera, FixedView::Front).camera;
    CHECK(near(glm::normalize(camera.eye() - camera.target), {0, 0, 1}));
    const auto right = rtx::scene::orbited(camera, 90.0F, 0.0F);
    REQUIRE(right);
    CHECK(near(glm::normalize(right->camera.eye() - camera.target), {1, 0, 0}));
    CHECK(right->camera.distance == Approx(camera.distance));
    const auto up = rtx::scene::orbited(camera, 0.0F, 200.0F);
    REQUIRE(up);
    CHECK(up->pitchLimited);
    CHECK(up->camera.pitch == Approx(OrbitCamera::kMaxPitch));
}

TEST_CASE("Fixed views look from their side", "[viewer][camera]") {
    OrbitCamera camera;
    camera.reset();
    const std::vector<std::pair<FixedView, glm::vec3>> views{
        {FixedView::Front, {0, 0, 1}}, {FixedView::Back, {0, 0, -1}},
        {FixedView::Left, {-1, 0, 0}}, {FixedView::Right, {1, 0, 0}},
        {FixedView::Top, {0, 1, 0}},   {FixedView::Bottom, {0, -1, 0}}};
    for (const auto& [view, side] : views) {
        const OrbitCamera moved = rtx::scene::viewedFrom(camera, view).camera;
        CHECK(near(glm::normalize(moved.eye() - moved.target), side, 0.02F));
        CHECK(moved.distance == camera.distance);
    }
    // From above, +X is right in the picture.
    CHECK(near(rtx::scene::viewedFrom(camera, FixedView::Top).camera.right(), {1, 0, 0}));
}

TEST_CASE("A framed box is in the picture", "[viewer][camera]") {
    OrbitCamera camera;
    camera.reset();
    for (const float aspect : {0.4F, 1.0F, 2.5F}) {
        for (const FixedView view : {FixedView::Front, FixedView::Top, FixedView::Left}) {
            const rtx::scene::Aabb box{.min = {5.0F, -1.0F, 2.0F}, .max = {15.0F, 0.0F, 3.0F}};
            const auto moved =
                rtx::scene::framed(rtx::scene::viewedFrom(camera, view).camera, box, aspect);
            REQUIRE(moved);
            float largest = 0.0F;
            for (int i = 0; i < 8; ++i) {
                const glm::vec4 corner{(i & 1) != 0 ? box.max.x : box.min.x,
                                       (i & 2) != 0 ? box.max.y : box.min.y,
                                       (i & 4) != 0 ? box.max.z : box.min.z, 1.0F};
                const glm::vec4 clip =
                    moved->camera.projection(aspect) * moved->camera.view() * corner;
                REQUIRE(clip.w > 0.0F);
                largest = std::max({largest, std::abs(clip.x / clip.w), std::abs(clip.y / clip.w)});
            }
            CHECK(largest <= 1.0F);
            CHECK(largest > 0.3F);  // and not tiny
        }
    }
    CHECK(rtx::scene::framed(camera, {.min = {1, 1, 1}, .max = {1, 1, 1}}, 1.0F));
}

TEST_CASE("Closer and farther take a factor", "[viewer][camera]") {
    Fixture f;
    const float distance = f.viewer.view.distance;
    (void)f.ask("/camera closer 2");
    CHECK(f.viewer.view.distance == Approx(distance / 2.0F));
    (void)f.ask("/camera farther 2");
    CHECK(f.viewer.view.distance == Approx(distance));
    (void)f.ask("/camera closer");
    CHECK(f.viewer.view.distance == Approx(distance / 1.5F));
    const auto steps = f.editor.undoSteps();
    CHECK(f.ask("/camera closer 0.5").starts_with("[error]"));
    CHECK(f.ask("/camera closer 0").starts_with("[error]"));
    CHECK(f.ask("/camera sideways").starts_with("[error]"));
    CHECK(f.ask("/camera front 1").starts_with("[error]"));
    CHECK(f.editor.undoSteps() == steps);
    (void)f.ask("/camera reset");
    CHECK(f.viewer.view == f.viewer.defaultCamera());
    CHECK(f.ask("/camera reset").contains("there already"));
}

TEST_CASE("Hidden objects and the camera", "[viewer][camera]") {
    Fixture f;
    CHECK(f.ask("/hide lucy").contains("is a mesh"));
    CHECK(f.ask("/hide #2") == "lucy_1 (#2) is hidden now.");
    CHECK(f.ask("/hide lucy_1") == "lucy_1 (#2) is hidden already.");
    CHECK(f.mirror.instances.empty());
    CHECK(f.ask("/list").contains("lucy_1 (hidden)"));
    CHECK(f.ask("/camera frame lucy").starts_with("[error]"));
    CHECK(f.ask("/camera frame lucy_1").contains("is hidden"));
    CHECK(f.ask("/move lucy_1 0 3 0").contains("0 3 0"));
    CHECK(f.ask("/show lucy_1") == "lucy_1 (#2) is visible now.");
    CHECK(f.mirror.matches(f.scene));
    (void)f.ask("/camera frame lucy");
    CHECK(near(f.viewer.view.target, {0, 3, 0}, 0.1F));
}

// --- Snapshots ---

TEST_CASE("Names of snapshots cannot leave the folder", "[viewer][snapshot]") {
    for (const char* name :
         {"../secret", "..",         ".",        "a/b",     "a\\b", "C:evil",   "C:\\evil",
          "/etc/x",    "//server/x", "nul",      "NUL.png", "com1", "Lpt9.txt", "a\nb",
          "a:stream",  "x*",         "x?",       "",        "   ",  ".png",     "..png",
          "name.",     ".hidden",    "con .txt", "\xFF"}) {
        INFO(name);
        CHECK_FALSE(snapshotName(name));
    }
    CHECK_FALSE(snapshotName(std::string(101, 'x')));
    CHECK(snapshotName("кіт на столі") == "кіт на столі");
    CHECK(snapshotName(" view.PNG ") == "view");
    CHECK(snapshotName("v1.2") == "v1.2");
    CHECK(snapshotName("common") == "common");
    CHECK(snapshotName(std::chrono::local_days{std::chrono::year{2026} / 12 / 23} +
                       std::chrono::seconds{65}) == "2026-12-23_00-01-05");
}

TEST_CASE("A snapshot never replaces a file", "[viewer][snapshot]") {
    const Folder folder;
    const auto first = writeSnapshot(folder.path, "кіт", "one");
    const auto second = writeSnapshot(folder.path, "кіт", "two");
    REQUIRE(first);
    REQUIRE(second);
    CHECK(rtx::core::utf8(first->filename()) == "кіт.png");
    CHECK(rtx::core::utf8(second->filename()) == "кіт_2.png");
    std::ifstream file(*first, std::ios::binary);
    CHECK(std::string{std::istreambuf_iterator<char>{file}, {}} == "one");
}

TEST_CASE("Undo leaves a saved snapshot alone", "[viewer][snapshot]") {
    Fixture f;
    const Folder folder;
    f.viewer.folder = folder.path;
    (void)f.ask("/camera top");
    const std::string answer = f.ask("/snapshot view");
    CHECK(answer == "Saved 4x3 pixels: " + rtx::core::utf8(folder.path / "view.png"));
    CHECK(f.ask("/undo").contains("camera"));
    CHECK(std::filesystem::exists(folder.path / "view.png"));
    CHECK(f.ask("/snapshot ../view").starts_with("[error] Nothing was saved"));
    CHECK_FALSE(f.ask("/snapshot").starts_with("[error]"));
    CHECK(std::distance(std::filesystem::directory_iterator{folder.path}, {}) == 2);
}
