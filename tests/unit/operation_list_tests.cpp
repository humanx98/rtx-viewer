// Lists of operations that take effect together or not at all (specs/014-operation-lists).

#include "fake_mirror.hpp"
#include "fake_viewer.hpp"
#include "operations/scene_operations.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace rtx::operations;
using rtx::core::ErrorCode;
using rtx::scene::ChangeMode;
using rtx::scene::FixedView;

namespace {

using Calls = std::vector<std::string>;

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
    std::vector<std::size_t> observed;
    std::optional<ListResult> result;

    Fixture() {
        (void)editor.addMesh("tri", makeTriangle(), kSource, rtx::scene::Undoable::No);
        mirror.calls.clear();
    }
    void submit(std::vector<Operation> list, rtx::scene::UndoGroup group) {
        result.reset();
        operations.submitList(
            std::move(list), group,
            [this](std::size_t entry, const Step& step) {
                if (entry == 0) {
                    observed.clear();
                }
                CHECK(step.result);
                observed.push_back(entry);
            },
            [this](const ListResult& r) { result = r; });
        operations.update();
    }
    const ListResult& run(std::vector<Operation> list) {
        submit(std::move(list), editor.newGroup());
        REQUIRE(result);
        return *result;
    }
    Result undo() {
        std::optional<Result> undone;
        operations.submit(Undo{}, [&](const Result& r) { undone = r; });
        operations.update();
        while (operations.loading()) {
            operations.modelLoaded(makeTriangle());
        }
        REQUIRE(undone);
        return *undone;
    }
    [[nodiscard]] glm::vec3 position(std::string_view name) const {
        return scene.findInstance(name)->transform.position;
    }
};

ChangePosition put(std::string instance, float x) {
    return {.instance = std::move(instance), .value = {x, 0, 0}, .mode = ChangeMode::Set};
}
ChangePosition fails() {
    return put("horse", 1);
}

}  // namespace

TEST_CASE("Entries run in order and questions see the entries before them", "[list]") {
    Fixture f;
    const auto& result =
        f.run({DescribeInstance{.instance = "tri_1"}, put("tri_1", 1),
               DescribeInstance{.instance = "tri_1"}, put("tri_1", 2), ListScene{}});
    REQUIRE_FALSE(result.failure);
    REQUIRE(result.steps.size() == 5);
    CHECK(f.observed == std::vector<std::size_t>{0, 1, 2, 3, 4});
    const auto seen = [&](std::size_t i) {
        return std::get<InstanceDescription>(*result.steps[i].result).summary.transform.position.x;
    };
    CHECK(seen(0) == 0.0F);
    CHECK(seen(2) == 1.0F);
    CHECK(
        std::get<SceneList>(*result.steps[4].result).meshes[0].instances[0].transform.position.x ==
        2.0F);
}

TEST_CASE("The renderer is told once about a list and once about its undo", "[list][undo]") {
    Fixture f;
    std::vector<Operation> list;
    for (int i = 0; i < 200; ++i) {
        list.emplace_back(AddObject{.model = "tri", .name = {}});
        list.emplace_back(put("tri", static_cast<float>(i + 1)));  // the new one
    }
    REQUIRE_FALSE(f.run(std::move(list)).failure);
    CHECK(f.mirror.calls == Calls{"set instances"});
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.scene.instances().size() == 201);
    CHECK(f.position("tri_1").x == 0.0F);
    CHECK(f.position("tri_201").x == 200.0F);

    CHECK(f.editor.undoSteps() == 1);
    f.mirror.calls.clear();
    const auto undone = f.undo();
    REQUIRE(undone);
    CHECK(f.scene.instances().size() == 1);
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.mirror.calls == Calls{"set instances"});
    CHECK(std::get<ChangeUndone>(*undone).what.starts_with("list of 400 changes: add instance"));
    CHECK(std::get<ChangeUndone>(*undone).stepsLeft == 0);
}

TEST_CASE("A list that fails anywhere leaves everything as it was", "[list][undo]") {
    Fixture f;
    (void)f.run({put("tri_1", 7)});
    const auto camera = f.viewer.view;
    const auto next = f.scene.nextId();
    f.mirror.calls.clear();
    const std::vector<Operation> changes{
        AddInstance{.mesh = "tri", .name = "new"},
        put("new", 3),
        RenameObject{.object = "tri_1", .name = "other"},
        SetVisible{.instance = "other", .visible = false},
        ViewFrom{.view = FixedView::Top},
        ChangeSetting{.setting = Setting::Vsync, .value = "off"},
        ChangeSetting{.setting = Setting::SharedBuffer, .value = "off"},
        ChangeSetting{.setting = Setting::Vsync, .value = "on"},
        ChangeSetting{.setting = Setting::Pause, .value = "on"},
        ClearScene{},
    };
    for (const std::size_t at : {std::size_t{0}, changes.size() / 2, changes.size()}) {
        INFO(at);
        auto list = changes;
        list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), fails());
        const auto& result = f.run(std::move(list));
        REQUIRE(result.failure);
        CHECK(result.failure->entry == at);
        CHECK(result.failure->error.message.contains("horse"));
        CHECK(result.steps.size() == at + 1);
        CHECK(f.scene.instances().size() == 1);
        CHECK(f.position("tri_1").x == 7.0F);
        CHECK(f.scene.instances()[0].visible);
        CHECK(f.scene.nextId() == next);
        CHECK(f.viewer.view == camera);
        CHECK(f.viewer.state.vsync);
        CHECK_FALSE(f.viewer.state.paused);
        CHECK(f.viewer.state.framePathChoices == FakeViewer{}.state.framePathChoices);
        CHECK(f.editor.undoSteps() == 1);
        CHECK(f.mirror.calls.empty());
        CHECK(f.mirror.matches(f.scene));
    }
    CHECK(f.undo());
    CHECK(f.position("tri_1").x == 0.0F);
}

TEST_CASE("A failed list costs no older step of undo", "[list][undo]") {
    Fixture f;
    for (int i = 1; i <= 100; ++i) {
        (void)f.run({put("tri_1", static_cast<float>(i))});
    }
    REQUIRE(f.editor.undoSteps() == 100);
    CHECK(f.run({put("tri_1", 500), put("tri_1", 501), fails()}).failure);
    CHECK(f.editor.undoSteps() == 100);
    CHECK_FALSE(f.run({put("tri_1", 500), put("tri_1", 501)}).failure);
    CHECK(f.editor.undoSteps() == 100);
    while (f.undo()) {
    }
    CHECK(f.position("tri_1").x == 1.0F);
}

TEST_CASE("Lists and single operations of one message are one step", "[list][undo]") {
    Fixture f;
    const auto camera = f.viewer.view;
    const auto group = f.editor.newGroup();
    f.operations.submitBatch({put("tri_1", 1)}, group, [](const auto&) {});
    f.operations.update();
    f.submit({AddInstance{.mesh = "tri", .name = {}}, put("tri", 2),
              ViewFrom{.view = FixedView::Front},
              ChangeSetting{.setting = Setting::Vsync, .value = "off"}, put("tri_1", 3)},
             group);
    f.submit({put("tri_1", 4)}, group);
    f.submit({put("tri_1", 5), fails()}, group);
    CHECK(f.position("tri_1").x == 4.0F);
    CHECK(f.editor.undoSteps() == 1);
    const auto undone = f.undo();
    REQUIRE(undone);
    CHECK(std::get<ChangeUndone>(*undone).changes == 3);  // two lists and a single one
    CHECK(f.position("tri_1").x == 0.0F);
    CHECK(f.scene.instances().size() == 1);
    CHECK(f.viewer.view == camera);
    CHECK(f.viewer.state.vsync);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Questions add no step", "[list][undo]") {
    Fixture f;
    CHECK_FALSE(f.run({ListScene{}, ListModels{}, DescribeSettings{}, DescribeCamera{},
                       DescribeObject{.object = "tri"}})
                    .failure);
    CHECK(f.editor.undoSteps() == 0);
    CHECK(f.mirror.calls.empty());
}

TEST_CASE("Models are loaded before anything of the list is seen", "[list]") {
    Fixture f;
    f.submit({put("tri_1", 1), AddObject{.model = "cube", .name = {}}, put("cube", 2),
              AddObject{.model = "lucy", .name = {}}, AddObject{.model = "cube", .name = {}},
              put("cube", 3)},
             f.editor.newGroup());
    REQUIRE(f.operations.loading());
    CHECK(f.loads == 1);
    CHECK(f.position("tri_1").x == 0.0F);
    CHECK(f.mirror.calls.empty());
    f.operations.modelLoaded(makeTriangle());
    f.operations.update();
    REQUIRE(f.operations.loading());
    CHECK(f.loads == 2);
    CHECK(f.position("tri_1").x == 0.0F);
    f.operations.modelLoaded(makeTriangle(3.0F));
    f.operations.update();
    REQUIRE(f.result);
    CHECK_FALSE(f.result->failure);
    CHECK(f.observed.size() == 6);
    CHECK(f.position("cube_1").x == 2.0F);
    CHECK(f.position("cube_2").x == 3.0F);
    CHECK(f.mirror.calls == Calls{"add mesh", "add mesh", "set instances"});
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.undo());
    CHECK(f.scene.meshes().size() == 1);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("A model that cannot be loaded fails its entry", "[list]") {
    Fixture f;
    f.submit({put("tri_1", 1), AddObject{.model = "cube", .name = {}}}, f.editor.newGroup());
    REQUIRE(f.operations.loading());
    f.operations.modelLoaded(rtx::core::makeError(ErrorCode::NotFound, "no file"));
    f.operations.update();
    REQUIRE(f.result);
    REQUIRE(f.result->failure);
    CHECK(f.result->failure->entry == 1);
    CHECK(f.position("tri_1").x == 0.0F);
    CHECK(f.operations.idle());
    CHECK_FALSE(f.run({put("tri_1", 1)}).failure);  // the queue goes on
}

TEST_CASE("Deleted meshes come back when the list fails, without reading them", "[list][undo]") {
    Fixture f;
    CHECK(f.run({DeleteMesh{.mesh = "tri"}, fails()}).failure);
    CHECK(f.scene.meshes().size() == 1);
    CHECK(f.loads == 0);
    CHECK(f.mirror.matches(f.scene));

    CHECK_FALSE(f.run({put("tri_1", 4), DeleteMesh{.mesh = "tri"}}).failure);
    CHECK(f.scene.empty());
    CHECK(f.mirror.matches(f.scene));
    REQUIRE(f.undo());
    CHECK(f.loads == 1);
    CHECK(f.position("tri_1").x == 0.0F);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("When the renderer fails, nothing of a list or an undo remains", "[list][undo]") {
    Fixture f;
    for (const char* call : {"set instances", "add mesh"}) {
        INFO(call);
        f.mirror.failingCall = call;
        f.submit({put("tri_1", 1), AddObject{.model = "cube", .name = {}},
                  ViewFrom{.view = FixedView::Top}},
                 f.editor.newGroup());
        const auto camera = f.viewer.view;
        f.operations.modelLoaded(makeTriangle());
        f.operations.update();
        REQUIRE(f.result);
        REQUIRE(f.result->failure);
        CHECK_FALSE(f.result->failure->entry);
        CHECK(f.result->failure->error.message.contains("out of memory"));
        CHECK(f.viewer.view == camera);
        CHECK(f.editor.undoSteps() == 0);
        f.mirror.failingCall.clear();
        CHECK(f.mirror.matches(f.scene));
    }
    (void)f.run({put("tri_1", 1), AddInstance{.mesh = "tri", .name = {}}, put("tri", 2)});
    f.mirror.failing = true;
    CHECK_FALSE(f.undo());
    f.mirror.failing = false;
    CHECK(f.editor.undoSteps() == 1);
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.undo());
    CHECK(f.scene.instances().size() == 1);
    CHECK(f.position("tri_1").x == 0.0F);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("What cannot be taken back is refused before anything is loaded", "[list]") {
    Fixture f;
    for (const Operation& operation : std::vector<Operation>{
             Undo{}, SaveSnapshot{}, ChangeSetting{.setting = Setting::Backend, .value = "hiprt"},
             ChangeSetting{.setting = Setting::RendererGpu, .value = "discrete"},
             ChangeSetting{.setting = Setting::ViewportGpu, .value = "discrete"}}) {
        const auto& result = f.run({AddObject{.model = "cube", .name = {}}, operation});
        REQUIRE(result.failure);
        CHECK(result.failure->entry == 1);
        CHECK(result.steps.empty());
    }
    CHECK(f.loads == 0);
}

TEST_CASE("A list has at most 1000 entries", "[list]") {
    Fixture f;
    std::vector<Operation> list(kLongestList, put("tri_1", 1));
    CHECK_FALSE(f.run(list).failure);
    list.emplace_back(put("tri_1", 2));
    const auto& result = f.run(std::move(list));
    REQUIRE(result.failure);
    CHECK_FALSE(result.failure->entry);
    CHECK(result.failure->error.message.contains("1000"));
    CHECK(f.position("tri_1").x == 1.0F);
}
