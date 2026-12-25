#include "assistant/assistant.hpp"
#include "assistant/command_chat.hpp"
#include "fake_mirror.hpp"
#include "fake_viewer.hpp"
#include "scene/camera.hpp"
#include "ui/chat_view.hpp"
#include "ui/layout.hpp"
#include "ui/messages.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace rtx::ui;
namespace ops = rtx::operations;
using rtx::assistant::Changes;
using rtx::assistant::ChatEntry;
using rtx::assistant::Message;
using rtx::assistant::Reply;

namespace {

[[nodiscard]] Reply answer(std::uint64_t turn, std::string text) {
    return {.blocks = {std::move(text)}, .turn = turn};
}

[[nodiscard]] Reply detail(std::uint64_t turn, std::string text) {
    return {.blocks = {std::move(text)}, .turn = turn, .detail = true};
}

struct Scene {
    rtx::scene::Scene scene;
    FakeMirror mirror;
    rtx::scene::SceneEditor editor{scene, mirror};
    FakeViewer viewer;
    ops::SceneOperations operations{editor, viewer, rtx::scene::ModelCatalog{{}},
                                    [](const rtx::scene::MeshSource&) {}};
    std::vector<Reply> replies;
    rtx::assistant::CommandChat commands{operations,
                                         [this](Reply r) { replies.push_back(std::move(r)); }};

    Scene() { (void)editor.addMesh("lucy", makeTriangle(), kSource); }

    Reply run(std::string_view command) {
        commands.run(command);
        operations.update();
        REQUIRE_FALSE(replies.empty());
        return replies.back();
    }
    ops::Result undoOnly(std::uint64_t mark) {
        ops::Result result = rtx::core::makeError(rtx::core::ErrorCode::Busy, "not run");
        operations.submit(ops::Undo{.only = mark}, [&](const ops::Result& r) { result = r; });
        operations.update();
        return result;
    }
};

}  // namespace

TEST_CASE("The panel is at the right with a margin around it", "[ui]") {
    const PanelLayout layout = layOut({.width = 1600.0F, .height = 900.0F}, 1.0F, true);
    CHECK(layout.panel.x == 1332.0F);
    CHECK(layout.panel.y == 12.0F);
    CHECK(layout.panel.width == 256.0F);
    CHECK(layout.panel.height == 876.0F);
    CHECK(layout.freeWidth == 1320.0F);
    CHECK(layout.pictureFree == Catch::Approx(0.825F));

    const PanelLayout twice = layOut({.width = 3200.0F, .height = 1800.0F}, 2.0F, true);
    CHECK(twice.panel.width == 512.0F);
    CHECK(twice.pictureFree == Catch::Approx(0.825F));
}

TEST_CASE("Without the panel all of the picture is free", "[ui]") {
    const PanelLayout layout = layOut({.width = 1600.0F, .height = 900.0F}, 1.0F, false);
    CHECK(layout.freeWidth == 1600.0F);
    CHECK(layout.pictureFree == 1.0F);
    CHECK(pictureShift(layout.pictureFree) == 0.0F);
}

TEST_CASE("The panel fits into small windows", "[ui]") {
    for (const float width : {1.0F, 20.0F, 100.0F, 280.0F, 330.0F}) {
        const PanelLayout layout = layOut({.width = width, .height = 200.0F}, 1.0F, true);
        CHECK(layout.panel.width >= 1.0F);
        CHECK(layout.panel.x >= 0.0F);
        CHECK(layout.freeWidth >= 0.0F);
        // Hardly anything is free: the camera uses all of the picture.
        CHECK(layout.pictureFree == 1.0F);
    }
    CHECK(layOut({.width = 280.0F, .height = 1.0F}, 1.0F, true).panel.width == 256.0F);
    CHECK(layOut({.width = 280.0F, .height = 1.0F}, 1.0F, true).panel.height == 1.0F);
}

TEST_CASE("The target is in the middle of the free part and frames fit there", "[ui][camera]") {
    const Size window{.width = 1600.0F, .height = 900.0F};
    const float free = layOut(window, 1.0F, true).pictureFree;
    const float whole = window.width / window.height;
    rtx::scene::OrbitCamera camera;
    camera.reset(whole * free);
    const glm::mat4 clip = camera.projection(whole, pictureShift(free)) * camera.view();
    const auto across = [&](const glm::vec3& point) {
        const glm::vec4 p = clip * glm::vec4{point, 1.0F};
        return p.x / p.w;
    };
    // -1 is the left edge of the window and 1 the right one.
    CHECK(across(camera.target) == Catch::Approx(free - 1.0F).margin(1e-5));
    for (const float x : {-1.0F, 1.0F}) {
        for (const float y : {-1.0F, 1.0F}) {
            for (const float z : {-1.0F, 1.0F}) {
                CHECK(across({x, y, z}) > -1.0F);
                CHECK(across({x, y, z}) < (2.0F * free) - 1.0F);
            }
        }
    }
}

TEST_CASE("Errors stay in the list and leave the picture after a while", "[ui]") {
    MessageLog log;
    log.add("broken");
    log.showNote("saved");
    REQUIRE(log.messages().size() == 1);
    CHECK(log.overPicture(100.0).size() == 2);
    CHECK_FALSE(log.overPicture(100.0)[0].error);
    CHECK(log.overPicture(100.0 + MessageLog::kNoteSeconds + 0.1).size() == 1);
    CHECK(log.overPicture(100.0 + MessageLog::kErrorSeconds + 0.1).empty());
    CHECK(log.messages().size() == 1);
    log.clear();
    CHECK(log.empty());
}

TEST_CASE("Only a few messages are over the picture and the same one is there once", "[ui]") {
    MessageLog log;
    for (int i = 0; i < 100; ++i) {
        log.add("the same");
    }
    CHECK(log.overPicture(0.0).size() == 1);
    log.add("a");
    log.add("b");
    log.add("c");
    REQUIRE(log.overPicture(0.0).size() == MessageLog::kMostOverPicture);
    CHECK(log.overPicture(0.0)[0].text == "c");
    log.dismiss(0);
    CHECK(log.overPicture(0.0)[0].text == "b");
    log.dismiss(7);
    CHECK(log.overPicture(0.0).size() == 2);
}

TEST_CASE("What Claude did is folded under its answer", "[ui]") {
    std::vector<ChatEntry> chat{Message{.text = "up", .phrases = {}}, detail(1, "/move"),
                                detail(1, "/scale")};
    // Shown as long as there is no answer.
    CHECK_FALSE(isFolded(chat, 1));
    chat.emplace_back(Message{.text = "/undo", .phrases = {}});
    chat.emplace_back(Reply{.blocks = {"undone"}});
    chat.emplace_back(answer(1, "Done"));
    CHECK_FALSE(isFolded(chat, 0));
    CHECK(isFolded(chat, 1));
    CHECK(isFolded(chat, 2));
    CHECK_FALSE(isFolded(chat, 4));
    CHECK_FALSE(isFolded(chat, 5));
    CHECK(foldedUnder(chat, 5) == std::vector<std::size_t>{1, 2});
    CHECK(foldedUnder(chat, 4).empty());

    // What ends after Stop has no answer below it.
    chat.emplace_back(detail(1, "/late"));
    chat.emplace_back(detail(2, "/next"));
    chat.emplace_back(answer(2, "Next"));
    CHECK_FALSE(isFolded(chat, 6));
    CHECK(isFolded(chat, 7));
    CHECK(foldedUnder(chat, 8) == std::vector<std::size_t>{7});
}

TEST_CASE("The line about changes tells how many and whether they can be taken back", "[ui]") {
    CHECK(describe(Changes{.count = 1, .mark = 4}) == "1 change");
    CHECK(describe(Changes{.count = 3, .mark = 4, .undone = true}) == "3 changes, taken back");
    CHECK(canTakeBack({.count = 1, .mark = 4}, 4));
    CHECK_FALSE(canTakeBack({.count = 1, .mark = 4}, 5));
    CHECK_FALSE(canTakeBack({.count = 1, .mark = 0}, 0));
    CHECK_FALSE(canTakeBack({.count = 1, .mark = 4, .undone = true}, 4));
    CHECK(copyText(Message{.text = "text", .phrases = {}}) == "text");
    CHECK(copyText(answer(1, "answer")) == "answer");
}

TEST_CASE("Undo of a message takes back only what the message has changed", "[ui][undo]") {
    Scene f;
    const Reply first = f.run("/move lucy_1 0 1 0");
    REQUIRE(first.changes);
    CHECK(first.changes->count == 1);
    CHECK(first.changes->mark == f.operations.newestChange());
    CHECK_FALSE(f.run("/list").changes);

    const Reply second = f.run("/move lucy_1 0 1 0");
    REQUIRE(second.changes);
    CHECK(second.changes->mark != first.changes->mark);
    CHECK_FALSE(f.undoOnly(first.changes->mark));  // something is newer
    CHECK(f.scene.instances()[0].transform.position.y == 2.0F);

    CHECK(f.undoOnly(second.changes->mark));
    CHECK(f.scene.instances()[0].transform.position.y == 1.0F);
    CHECK_FALSE(f.undoOnly(second.changes->mark));  // a second click
    CHECK(f.scene.instances()[0].transform.position.y == 1.0F);
    // Now the first one is the newest again.
    CHECK(f.operations.newestChange() == first.changes->mark);
    CHECK(f.undoOnly(first.changes->mark));
    CHECK(f.scene.instances()[0].transform.position.y == 0.0F);
}

TEST_CASE("A movement of the camera by hand is a newer change", "[ui][undo]") {
    Scene f;
    const Reply moved = f.run("/move lucy_1 0 1 0");
    f.operations.cameraMovedByHand(f.viewer.camera());
    CHECK_FALSE(canTakeBack(*moved.changes, f.operations.newestChange()));
    CHECK_FALSE(f.undoOnly(moved.changes->mark));
    CHECK(f.scene.instances()[0].transform.position.y == 1.0F);
}
