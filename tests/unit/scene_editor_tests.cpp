#include "fake_mirror.hpp"
#include "scene/names.hpp"
#include "scene/scene_editor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <variant>
#include <vector>

using namespace rtx::scene;
using rtx::core::ErrorCode;

namespace {

struct Fixture {
    Scene scene;
    FakeMirror mirror;
    SceneEditor editor{scene, mirror};

    ObjectId add(const std::string& name) { return editor.add(name, makeTriangle(), kSource)->id; }
    [[nodiscard]] const SceneObject& object(ObjectId id) const { return *scene.find(id); }
};

struct State {
    ObjectId id;
    std::string name;
    glm::mat4 placement;
    Transform transform;
    bool exact;
    bool operator==(const State&) const = default;
};

std::vector<State> snapshot(const Scene& scene) {
    std::vector<State> states;
    for (const SceneObject& o : scene.objects()) {
        states.push_back({o.id, o.name, o.placement, o.transform, o.transformExact});
    }
    return states;
}

glm::mat4 skewed(const SceneObject& object) {
    glm::mat4 matrix = object.placement;
    matrix[1].x = 0.2F;
    return matrix;
}

}  // namespace

TEST_CASE("Names are compared without the case of A-Z", "[names]") {
    CHECK(sameName("Lucy", "lUCY"));
    CHECK_FALSE(sameName("lucy", "lucy2"));
    CHECK(sameName("куля A", "куля a"));
    CHECK(nameLess("alpha", "Beta"));
}

TEST_CASE("Names that cannot be told from ids or written in quotes are refused", "[names]") {
    CHECK(checkedName("  my model ").value() == "my model");
    CHECK(checkedName("куля 2").value() == "куля 2");
    for (const char* bad : {"", "   ", "#3", "#x", "42", "a\"b", "a\nb"}) {
        INFO(bad);
        CHECK_FALSE(checkedName(bad).has_value());
    }
    CHECK(checkedName(std::string(64, 'x')).has_value());
    CHECK_FALSE(checkedName(std::string(65, 'x')).has_value());
}

TEST_CASE("A name that is taken gets the next free number", "[names]") {
    const std::vector<std::string> used{"lucy", "lucy-2", "part-7", "scan-010", "-"};
    const auto taken = [&](std::string_view n) { return std::ranges::contains(used, n); };
    CHECK(uniqueName("cube", taken) == "cube");
    CHECK(uniqueName("lucy", taken) == "lucy-3");
    CHECK(uniqueName("lucy-2", taken) == "lucy-3");
    CHECK(uniqueName("part-7", taken) == "part-8");
    CHECK(uniqueName("scan-010", taken) == "scan-010-2");
    CHECK(uniqueName("-", taken) == "--2");
}

TEST_CASE("Added objects have unique names, and the renderer gets them", "[editor]") {
    Fixture f;
    CHECK(f.object(f.add("lucy")).name == "lucy");
    CHECK(f.object(f.add("Lucy")).name == "Lucy-2");
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.object(ObjectId{1}).transform == Transform{});
}

TEST_CASE("Objects are found by id, name and number", "[editor]") {
    Fixture f;
    const ObjectId lucy = f.add("lucy");
    const ObjectId two = f.add("my model");
    const ObjectId number = f.add("1");  // from a file 1.obj
    CHECK(f.editor.resolve("LUCY").value() == lucy);
    CHECK(f.editor.resolve("my model").value() == two);
    CHECK(f.editor.resolve("#1").value() == lucy);
    CHECK(f.editor.resolve("1").value() == number);
    CHECK(f.editor.resolve("2").value() == two);

    const auto unknown = f.editor.resolve("cube");
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().code == ErrorCode::NotFound);
    CHECK(unknown.error().message.contains("lucy (#1), my model (#2)"));
    CHECK_FALSE(f.editor.resolve("#9").has_value());
    CHECK_FALSE(f.editor.resolve("#").has_value());
    CHECK_FALSE(f.editor.resolve("").has_value());
}

TEST_CASE("Values that were set are read back unchanged", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    (void)f.editor.changePosition(id, {1.1F, 2.2F, 3.3F}, ChangeMode::Set);
    (void)f.editor.changeRotation(id, {10, 270, -400}, ChangeMode::Set);
    (void)f.editor.changeScale(id, {1, -2, 0.3F}, ChangeMode::Set);
    CHECK(f.object(id).transform == Transform{.position = {1.1F, 2.2F, 3.3F},
                                              .rotation = {10, 270, -400},
                                              .scale = {1, -2, 0.3F}});
    CHECK(f.object(id).placement == placementMatrix(f.object(id).transform, f.object(id).bounds));
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Changes are applied on top of the present values", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    for (int i = 0; i < 2; ++i) {
        (void)f.editor.changePosition(id, {1, 0, -2}, ChangeMode::Change);
        (void)f.editor.changeScale(id, {2, 1, 3}, ChangeMode::Change);
        (void)f.editor.changeRotation(id, {0, 45, 0}, ChangeMode::Change);
    }
    CHECK(f.object(id).transform ==
          Transform{.position = {2, 0, -4}, .rotation = {0, 90, 0}, .scale = {4, 1, 9}});
    // Around the axis of the scene, not of the object.
    (void)f.editor.changeRotation(id, {90, 0, 0}, ChangeMode::Change);
    const glm::vec3 x{rotationMatrix(f.object(id).transform.rotation) * glm::dvec3{1, 0, 0}};
    CHECK(glm::length(x - glm::vec3{0, 1, 0}) < 1.0e-5F);
}

TEST_CASE("A placement change does not touch the geometry", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    f.mirror.calls.clear();
    (void)f.editor.changePosition(id, {1, 0, 0}, ChangeMode::Set);
    (void)f.editor.setMatrix(id, glm::mat4{1.0F});
    (void)f.editor.undo();
    CHECK(f.mirror.calls == std::vector<std::string>{"place", "place", "place"});
}

TEST_CASE("Values that would break the picture are refused and change nothing", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    const auto before = snapshot(f.scene);
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    constexpr float kInf = std::numeric_limits<float>::infinity();
    CHECK_FALSE(f.editor.changePosition(id, {kInf, 0, 0}, ChangeMode::Set).has_value());
    CHECK_FALSE(f.editor.changePosition(id, {0, 2.0e6F, 0}, ChangeMode::Set).has_value());
    CHECK_FALSE(f.editor.changeRotation(id, {kNan, 0, 0}, ChangeMode::Set).has_value());
    CHECK_FALSE(f.editor.changeRotation(id, {kInf, 0, 0}, ChangeMode::Change).has_value());
    CHECK_FALSE(f.editor.changeScale(id, {1, 0, 1}, ChangeMode::Set).has_value());
    CHECK_FALSE(f.editor.changeScale(id, {1, 0, 1}, ChangeMode::Change).has_value());
    CHECK_FALSE(f.editor.changeScale(id, {1, 1, 1.0e5F}, ChangeMode::Set).has_value());
    CHECK_FALSE(f.editor.setMatrix(id, glm::mat4{0.0F}).has_value());
    glm::mat4 flat{1.0F};
    flat[2] = flat[1];
    CHECK_FALSE(f.editor.setMatrix(id, flat).has_value());
    glm::mat4 projective{1.0F};
    projective[0][3] = 0.5F;
    CHECK_FALSE(f.editor.setMatrix(id, projective).has_value());
    CHECK_FALSE(f.editor.changePosition(ObjectId{9}, {}, ChangeMode::Set).has_value());
    CHECK(snapshot(f.scene) == before);
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.editor.undoSteps() == 1);
}

TEST_CASE("A matrix with skew keeps it until rotation or scale are set", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    const auto placed = f.editor.setMatrix(id, skewed(f.object(id)));
    REQUIRE(placed.has_value());
    CHECK_FALSE(placed->object.transformExact);

    CHECK_FALSE(f.editor.changePosition(id, {5, 6, 7}, ChangeMode::Set)->skewRemoved);
    CHECK(glm::length(f.object(id).transform.position - glm::vec3{5, 6, 7}) < 1.0e-5F);
    CHECK_FALSE(f.editor.changeRotation(id, {0, 30, 0}, ChangeMode::Change)->skewRemoved);
    CHECK_FALSE(f.editor.changeScale(id, {2, 2, 2}, ChangeMode::Change)->skewRemoved);
    CHECK_FALSE(f.object(id).transformExact);
    CHECK(f.mirror.matches(f.scene));

    const auto set = f.editor.changeRotation(id, {0, 0, 0}, ChangeMode::Set);
    CHECK(set->skewRemoved);
    CHECK(set->object.transformExact);
}

TEST_CASE("A duplicate is an object of its own at the same place", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    (void)f.editor.changePosition(id, {1, 2, 3}, ChangeMode::Set);
    const auto copy = f.editor.duplicate(id);
    REQUIRE(copy.has_value());
    CHECK(copy->name == "a-2");
    CHECK(copy->id != id);
    CHECK(copy->placement == f.object(id).placement);
    CHECK(copy->mesh == f.object(id).mesh);
    CHECK(f.editor.duplicate(id, "b")->name == "b");
    CHECK_FALSE(f.editor.duplicate(id, "B").has_value());
    (void)f.editor.changePosition(copy->id, {0, 0, 0}, ChangeMode::Set);
    CHECK(f.object(id).transform.position == glm::vec3{1, 2, 3});
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Renaming", "[editor]") {
    Fixture f;
    const ObjectId a = f.add("a");
    (void)f.add("b");
    CHECK_FALSE(f.editor.rename(a, "B").has_value());
    CHECK_FALSE(f.editor.rename(a, "#1").has_value());
    CHECK(f.editor.rename(a, "A")->name == "A");  // only the case
    CHECK(f.editor.rename(a, " statue ")->name == "statue");
    CHECK(f.editor.resolve("statue").value() == a);
}

TEST_CASE("Undo takes every change back in reverse order", "[editor][undo]") {
    Fixture f;
    (void)f.editor.add("start", makeTriangle(), kSource, Undoable::No);
    std::vector<std::vector<State>> states{snapshot(f.scene)};
    const auto step = [&](const auto& result) {
        REQUIRE(result.has_value());
        states.push_back(snapshot(f.scene));
    };
    const ObjectId id{1};
    step(f.editor.add("lucy", makeTriangle(), kSource));
    step(f.editor.changePosition(id, {1, 2, 3}, ChangeMode::Set));
    step(f.editor.changeRotation(id, {10, 20, 30}, ChangeMode::Change));
    step(f.editor.duplicate(id));
    step(f.editor.changeScale(id, {2, 2, 2}, ChangeMode::Change));
    step(f.editor.setMatrix(id, skewed(f.object(id))));
    step(f.editor.changeScale(id, {1, 1, 1}, ChangeMode::Set));
    step(f.editor.rename(id, "statue"));
    step(f.editor.remove(id));
    step(f.editor.add("start", makeTriangle(),
                      kSource));  // takes the old name of the deleted object
    step(f.editor.remove(ObjectId{2}));

    while (states.size() > 1) {
        states.pop_back();
        REQUIRE(f.editor.undo().has_value());
        CHECK(snapshot(f.scene) == states.back());
        CHECK(f.mirror.matches(f.scene));
    }
    CHECK_FALSE(f.editor.undo().has_value());
    CHECK(f.scene.size() == 1);
}

TEST_CASE("A deleted object comes back with its id and its place in the list", "[editor][undo]") {
    Fixture f;
    (void)f.add("a");
    const ObjectId b = f.add("b");
    (void)f.add("c");
    (void)f.editor.remove(b);
    CHECK_FALSE(f.editor.resolve("b").has_value());
    CHECK(f.editor.undo()->what == "delete b (#2)");
    REQUIRE(f.scene.size() == 3);
    CHECK(f.scene.objects()[1].id == b);
}

TEST_CASE("A mesh is released with the last object that uses it", "[editor][undo]") {
    Fixture f;
    const ObjectId id = f.add("a");
    const std::weak_ptr<const Mesh> mesh = f.object(id).mesh;
    // Every kind of history entry about the object.
    (void)f.editor.changePosition(id, {1, 2, 3}, ChangeMode::Set);
    (void)f.editor.setMatrix(id, skewed(f.object(id)));
    (void)f.editor.rename(id, "b");
    const ObjectId copy = f.editor.duplicate(id)->id;
    (void)f.editor.remove(id);
    CHECK_FALSE(mesh.expired());
    (void)f.editor.remove(copy);
    CHECK(mesh.expired());

    // The first undo needs the mesh again, the second one shares it.
    CHECK(f.editor.meshToUndo() == kSource);
    const auto steps = f.editor.undoSteps();
    CHECK_FALSE(f.editor.undo().has_value());
    CHECK(f.editor.undoSteps() == steps);
    CHECK(f.scene.empty());
    const auto undone = f.editor.undo(makeTriangle());
    REQUIRE(undone.has_value());
    CHECK_FALSE(undone->changedSource.has_value());
    CHECK_FALSE(f.editor.meshToUndo().has_value());
    REQUIRE(f.editor.undo().has_value());
    CHECK(f.object(id).mesh == f.object(copy).mesh);
    CHECK(f.object(id).name == "b");
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Undoing an added object releases its mesh", "[editor][undo]") {
    Fixture f;
    const std::weak_ptr<const Mesh> mesh = f.object(f.add("a")).mesh;
    (void)f.editor.undo();
    CHECK(mesh.expired());
}

TEST_CASE("A deleted object keeps its place when its file has changed", "[editor][undo]") {
    Fixture f;
    const ObjectId id = f.add("a");
    const Transform placed{.position = {1, 2, 3}, .rotation = {0, 90, 0}, .scale = {2, 2, 2}};
    (void)f.editor.changePosition(id, placed.position, ChangeMode::Set);
    (void)f.editor.changeRotation(id, placed.rotation, ChangeMode::Set);
    (void)f.editor.changeScale(id, placed.scale, ChangeMode::Set);
    (void)f.editor.setMatrix(id, skewed(f.object(id)));
    const Transform skew = f.object(id).transform;
    const ObjectId copy = f.editor.duplicate(id)->id;
    (void)f.editor.remove(copy);
    (void)f.editor.remove(id);

    const auto undone = f.editor.undo(makeTriangle(40.0F));
    REQUIRE(undone.has_value());
    CHECK(undone->changedSource == kSource);
    const SplitPlacement split = splitPlacement(f.object(id).placement, f.object(id).bounds);
    CHECK_FALSE(split.exact);
    CHECK(glm::length(split.transform.position - skew.position) < 1.0e-4F);
    CHECK(glm::length(split.transform.scale - skew.scale) < 1.0e-4F);

    // The copy had the old content as well, and shares the new one.
    CHECK(f.editor.meshToUndo().has_value());
    CHECK(f.editor.undo(makeTriangle(40.0F))->changedSource.has_value());
    CHECK(f.object(copy).mesh == f.object(id).mesh);
    CHECK(f.mirror.matches(f.scene));

    (void)f.editor.undo();  // the copy
    (void)f.editor.undo();  // the matrix
    CHECK(f.object(id).transform == placed);
    CHECK(f.object(id).placement == placementMatrix(placed, f.object(id).bounds));
    while (f.editor.undoSteps() > 1) {
        (void)f.editor.undo();
    }
    CHECK(f.object(id).placement == placementMatrix(Transform{}, f.object(id).bounds));
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("When the renderer refuses a deleted object, undo can be repeated", "[editor][undo]") {
    Fixture f;
    const ObjectId id = f.add("a");
    (void)f.editor.changePosition(id, {1, 0, 0}, ChangeMode::Set);
    (void)f.editor.remove(id);
    f.mirror.failing = true;
    CHECK_FALSE(f.editor.undo(makeTriangle(40.0F)).has_value());
    CHECK(f.scene.empty());
    CHECK(f.editor.undoSteps() == 3);
    f.mirror.failing = false;
    CHECK_FALSE(f.editor.undo(makeTriangle())->changedSource.has_value());
    CHECK(f.object(id).transform.position == glm::vec3{1, 0, 0});
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Meshes with the same content have the same fingerprint", "[mesh]") {
    CHECK(fingerprint(*makeTriangle()) == fingerprint(*makeTriangle()));
    CHECK(fingerprint(*makeTriangle()) != fingerprint(*makeTriangle(4.5F)));
    CHECK(std::get<FileSource>(fileSource("a/../b.obj")).path ==
          std::filesystem::current_path() / "b.obj");
}

TEST_CASE("An id is never given to another object, also after undo", "[editor][undo]") {
    Fixture f;
    const ObjectId first = f.add("a");
    (void)f.editor.undo();
    CHECK(f.add("b") > first);
}

TEST_CASE("The history keeps the last 100 changes", "[editor][undo]") {
    Fixture f;
    const ObjectId id = f.add("a");
    for (int i = 1; i <= 105; ++i) {
        (void)f.editor.changePosition(id, {static_cast<float>(i), 0, 0}, ChangeMode::Set);
    }
    CHECK(f.editor.undoSteps() == 100);
    while (f.editor.undo().has_value()) {
    }
    CHECK(f.object(id).transform.position.x == 5.0F);
}

TEST_CASE("When the renderer fails, scene and history stay as they were", "[editor]") {
    Fixture f;
    const ObjectId id = f.add("a");
    (void)f.editor.changePosition(id, {1, 0, 0}, ChangeMode::Set);
    const auto before = snapshot(f.scene);
    f.mirror.failing = true;
    CHECK_FALSE(f.editor.add("b", makeTriangle(), kSource).has_value());
    CHECK_FALSE(f.editor.duplicate(id).has_value());
    CHECK_FALSE(f.editor.remove(id).has_value());
    CHECK_FALSE(f.editor.changeScale(id, {2, 2, 2}, ChangeMode::Set).has_value());
    CHECK(f.editor.undo().error().message == "out of memory");
    CHECK(snapshot(f.scene) == before);
    CHECK(f.editor.undoSteps() == 2);
    f.mirror.failing = false;
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.editor.undo().has_value());
}
