#include "fake_mirror.hpp"
#include "scene/names.hpp"
#include "scene/scene_editor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace rtx::scene;
using rtx::core::ErrorCode;

namespace {

struct Fixture {
    Scene scene;
    FakeMirror mirror;
    SceneEditor editor{scene, mirror};

    AddedMesh addMesh(const std::string& name) {
        return editor.addMesh(name, makeTriangle(), kSource).value();
    }
    // The first instance of a new mesh.
    InstanceId add(const std::string& name) { return addMesh(name).instance.id; }
    [[nodiscard]] const SceneInstance& instance(InstanceId id) const { return *scene.find(id); }
    [[nodiscard]] const SceneMesh& mesh(MeshId id) const { return *scene.find(id); }
    [[nodiscard]] const Aabb& bounds(InstanceId id) const { return mesh(instance(id).mesh).bounds; }
};

struct InstanceState {
    InstanceId id;
    MeshId mesh;
    std::string name;
    glm::mat4 placement;
    Transform transform;
    bool exact;
    bool operator==(const InstanceState&) const = default;
};
struct State {
    std::vector<std::pair<MeshId, std::string>> meshes;
    std::vector<InstanceState> instances;
    bool operator==(const State&) const = default;
};

State snapshot(const Scene& scene) {
    State state;
    for (const SceneMesh& m : scene.meshes()) {
        state.meshes.emplace_back(m.id, m.name);
    }
    for (const SceneInstance& i : scene.instances()) {
        state.instances.push_back(
            {i.id, i.mesh, i.name, i.placement, i.transform, i.transformExact});
    }
    return state;
}

glm::mat4 skewed(const SceneInstance& instance) {
    glm::mat4 matrix = instance.placement;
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

TEST_CASE("Instances get the lowest free number", "[names]") {
    const std::vector<std::string_view> present{"lucy_1",  "LUCY_3",     "lucy",  "lucy_02",
                                                "lucy_2x", "lucy_99999", "lucy_", "cube_2"};
    CHECK(numberedName("lucy", present) == "lucy_2");
    CHECK(numberedName("cube", present) == "cube_1");
    CHECK(numberedName("lucy", {}) == "lucy_1");
    CHECK(numberedName("lucy", std::vector<std::string_view>{"lucy_1", "lucy_2"}) == "lucy_3");
}

TEST_CASE("A mesh is added with its first instance", "[editor]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");
    CHECK(lucy.mesh.name == "lucy");
    CHECK(lucy.instance.name == "lucy_1");
    CHECK(lucy.instance.mesh == lucy.mesh.id);
    CHECK(lucy.instance.transform == Transform{});
    // Another file with the same name.
    const AddedMesh other = f.addMesh("Lucy");
    CHECK(other.mesh.name == "Lucy-2");
    CHECK(other.instance.name == "Lucy-2_1");
    CHECK(f.editor.undoSteps() == 2);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Instances share the geometry of their mesh", "[editor]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");
    const long uses = lucy.mesh.geometry.use_count();
    f.mirror.calls.clear();
    const auto second = f.editor.addInstance(lucy.mesh.id);
    REQUIRE(second.has_value());
    CHECK(second->name == "lucy_2");
    CHECK(second->placement == lucy.instance.placement);
    CHECK(f.editor.addInstance(lucy.mesh.id, "statue")->name == "statue");
    CHECK_FALSE(f.editor.addInstance(lucy.mesh.id, "LUCY").has_value());
    CHECK_FALSE(f.editor.addInstance(lucy.mesh.id, "Statue").has_value());
    CHECK_FALSE(f.editor.addInstance(MeshId{99}).has_value());
    CHECK(f.mirror.calls == std::vector<std::string>{"add instances", "add instances"});
    CHECK(lucy.mesh.geometry.use_count() == uses);

    (void)f.editor.changePosition(second->id, {1, 0, 0}, ChangeMode::Set);
    CHECK(f.instance(lucy.instance.id).transform == Transform{});
    // A number that is free again is used again; the id is not.
    (void)f.editor.remove(second->id);
    const auto third = f.editor.addInstance(lucy.mesh.id);
    CHECK(third->name == "lucy_2");
    CHECK(third->id > second->id);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("A mesh stays without instances and can be used again", "[editor]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");
    f.mirror.calls.clear();
    REQUIRE(f.editor.remove(lucy.instance.id).has_value());
    CHECK(f.scene.instances().empty());
    CHECK(f.mesh(lucy.mesh.id).geometry == lucy.mesh.geometry);
    CHECK(f.editor.addInstance(lucy.mesh.id)->name == "lucy_1");
    CHECK(f.mirror.calls == std::vector<std::string>{"remove instance", "add instances"});
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Meshes and instances are found by id, name and number", "[editor]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");      // #1, #2
    const AddedMesh two = f.addMesh("my model");   // #3, #4
    const MeshId number = f.addMesh("1").mesh.id;  // from a file 1.obj
    CHECK(f.editor.resolve("LUCY").value() == ObjectId{lucy.mesh.id});
    CHECK(f.editor.resolve("lucy_1").value() == ObjectId{lucy.instance.id});
    CHECK(f.editor.resolve("#1").value() == ObjectId{lucy.mesh.id});
    CHECK(f.editor.resolve("1").value() == ObjectId{number});
    CHECK(f.editor.resolve("2").value() == ObjectId{lucy.instance.id});
    CHECK(f.editor.resolveMesh("#3").value() == two.mesh.id);
    CHECK(f.editor.resolveInstance("my model_1").value() == two.instance.id);

    const auto unknown = f.editor.resolve("cube");
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().code == ErrorCode::NotFound);
    CHECK(unknown.error().message.contains("Meshes: lucy (#1), my model (#3)"));
    CHECK(unknown.error().message.contains("Instances: lucy_1 (#2), my model_1 (#4)"));
    for (const char* bad : {"#99", "#", ""}) {
        CHECK_FALSE(f.editor.resolve(bad).has_value());
    }
}

TEST_CASE("A mesh given for an instance is explained, and the reverse", "[editor]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");
    (void)f.editor.addInstance(lucy.mesh.id);
    CHECK(f.editor.resolveInstance("lucy").error().message ==
          "lucy (#1) is a mesh and not an instance. Its instances: lucy_1 (#2), lucy_2 (#3).");
    CHECK(f.editor.resolveMesh("#2").error().message ==
          "lucy_1 (#2) is not a mesh but an instance of the mesh lucy (#1).");
    (void)f.editor.remove(InstanceId{2});
    (void)f.editor.remove(InstanceId{3});
    CHECK(f.editor.resolveInstance("lucy").error().message.ends_with("It has no instances."));
    CHECK(f.editor.resolveInstance("x").error().message.ends_with("The scene has no instances."));
}

TEST_CASE("A loaded mesh is found by its file", "[editor]") {
    Fixture f;
    const MeshSource cube = fileSource(std::filesystem::path{RTX_TEST_DATA_DIR} / "cube.obj");
    const MeshId id = f.editor.addMesh("cube", makeTriangle(), cube)->mesh.id;
    CHECK(f.editor.findMesh(cube)->id == id);
    const auto folder = std::filesystem::path{RTX_TEST_DATA_DIR};
    CHECK(f.editor.findMesh(FileSource{.path = folder / "." / "cube.obj"})->id == id);
    CHECK(f.editor.findMesh(FileSource{.path = folder / "missing.obj"}) == nullptr);
    CHECK(f.editor.findMesh(kSource) == nullptr);
}

TEST_CASE("Instances at the same place are found", "[editor]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");
    const InstanceId cube = f.add("cube");
    const auto same = f.editor.samePlace(lucy.instance);
    REQUIRE(same.size() == 1);
    CHECK(same[0].id == cube);
    (void)f.editor.changePosition(cube, {0.1F, 0, 0}, ChangeMode::Set);
    CHECK(f.editor.samePlace(lucy.instance).empty());
}

TEST_CASE("Values that were set are read back unchanged", "[editor]") {
    Fixture f;
    const InstanceId id = f.add("a");
    (void)f.editor.changePosition(id, {1.1F, 2.2F, 3.3F}, ChangeMode::Set);
    (void)f.editor.changeRotation(id, {10, 270, -400}, ChangeMode::Set);
    (void)f.editor.changeScale(id, {1, -2, 0.3F}, ChangeMode::Set);
    CHECK(f.instance(id).transform == Transform{.position = {1.1F, 2.2F, 3.3F},
                                                .rotation = {10, 270, -400},
                                                .scale = {1, -2, 0.3F}});
    CHECK(f.instance(id).placement == placementMatrix(f.instance(id).transform, f.bounds(id)));
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Changes are applied on top of the present values", "[editor]") {
    Fixture f;
    const InstanceId id = f.add("a");
    for (int i = 0; i < 2; ++i) {
        (void)f.editor.changePosition(id, {1, 0, -2}, ChangeMode::Change);
        (void)f.editor.changeScale(id, {2, 1, 3}, ChangeMode::Change);
        (void)f.editor.changeRotation(id, {0, 45, 0}, ChangeMode::Change);
    }
    CHECK(f.instance(id).transform ==
          Transform{.position = {2, 0, -4}, .rotation = {0, 90, 0}, .scale = {4, 1, 9}});
    // Around the axis of the scene, not of the instance.
    (void)f.editor.changeRotation(id, {90, 0, 0}, ChangeMode::Change);
    const glm::vec3 x{rotationMatrix(f.instance(id).transform.rotation) * glm::dvec3{1, 0, 0}};
    CHECK(glm::length(x - glm::vec3{0, 1, 0}) < 1.0e-5F);
}

TEST_CASE("A placement change does not touch the geometry", "[editor]") {
    Fixture f;
    const InstanceId id = f.add("a");
    f.mirror.calls.clear();
    (void)f.editor.changePosition(id, {1, 0, 0}, ChangeMode::Set);
    (void)f.editor.setMatrix(id, glm::mat4{1.0F});
    (void)f.editor.undo();
    CHECK(f.mirror.calls == std::vector<std::string>{"place", "place", "place"});
}

TEST_CASE("Values that would break the picture are refused and change nothing", "[editor]") {
    Fixture f;
    const InstanceId id = f.add("a");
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
    CHECK_FALSE(f.editor.changePosition(InstanceId{9}, {}, ChangeMode::Set).has_value());
    CHECK(snapshot(f.scene) == before);
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.editor.undoSteps() == 1);
}

TEST_CASE("A matrix with skew keeps it until rotation or scale are set", "[editor]") {
    Fixture f;
    const InstanceId id = f.add("a");
    const auto placed = f.editor.setMatrix(id, skewed(f.instance(id)));
    REQUIRE(placed.has_value());
    CHECK_FALSE(placed->instance.transformExact);

    CHECK_FALSE(f.editor.changePosition(id, {5, 6, 7}, ChangeMode::Set)->skewRemoved);
    CHECK(glm::length(f.instance(id).transform.position - glm::vec3{5, 6, 7}) < 1.0e-5F);
    CHECK_FALSE(f.editor.changeRotation(id, {0, 30, 0}, ChangeMode::Change)->skewRemoved);
    CHECK_FALSE(f.editor.changeScale(id, {2, 2, 2}, ChangeMode::Change)->skewRemoved);
    CHECK_FALSE(f.instance(id).transformExact);
    CHECK(f.mirror.matches(f.scene));

    const auto set = f.editor.changeRotation(id, {0, 0, 0}, ChangeMode::Set);
    CHECK(set->skewRemoved);
    CHECK(set->instance.transformExact);
}

TEST_CASE("Renaming a mesh or an instance", "[editor]") {
    Fixture f;
    const AddedMesh a = f.addMesh("a");
    (void)f.add("b");
    for (const char* bad : {"B", "b_1", "#1"}) {
        CHECK_FALSE(f.editor.rename(a.mesh.id, bad).has_value());
        CHECK_FALSE(f.editor.rename(a.instance.id, bad).has_value());
    }
    CHECK_FALSE(f.editor.rename(a.instance.id, "a").has_value());
    CHECK(f.editor.rename(a.mesh.id, "A").value() == "A");  // only the case
    CHECK(f.editor.rename(a.mesh.id, " statue ").value() == "statue");
    CHECK(f.instance(a.instance.id).name == "a_1");
    CHECK(f.editor.rename(a.instance.id, "A_1").value() == "A_1");
    CHECK(f.editor.addInstance(a.mesh.id)->name == "statue_1");
    CHECK_FALSE(f.editor.rename(MeshId{99}, "x").has_value());
    CHECK_FALSE(f.editor.rename(InstanceId{99}, "x").has_value());
}

TEST_CASE("Undo takes every change back in reverse order", "[editor][undo]") {
    Fixture f;
    const InstanceId start =
        f.editor.addMesh("start", makeTriangle(), kSource, Undoable::No)->instance.id;
    std::vector<State> states{snapshot(f.scene)};
    const auto step = [&](const auto& result) {
        REQUIRE(result.has_value());
        states.push_back(snapshot(f.scene));
    };
    step(f.editor.addMesh("lucy", makeTriangle(), kSource));
    const MeshId lucy{3};
    const InstanceId id{4};
    step(f.editor.changePosition(id, {1, 2, 3}, ChangeMode::Set));
    step(f.editor.changeRotation(id, {10, 20, 30}, ChangeMode::Change));
    step(f.editor.addInstance(lucy));
    step(f.editor.changeScale(id, {2, 2, 2}, ChangeMode::Change));
    step(f.editor.setMatrix(id, skewed(f.instance(id))));
    step(f.editor.changeScale(id, {1, 1, 1}, ChangeMode::Set));
    step(f.editor.rename(id, "statue"));
    step(f.editor.remove(id));
    step(f.editor.rename(lucy, "angel"));
    step(f.editor.remove(lucy));
    step(f.editor.addMesh("lucy", makeTriangle(), kSource));  // the old name of the deleted mesh
    step(f.editor.remove(start));

    while (states.size() > 1) {
        states.pop_back();
        const bool load = f.editor.meshToUndo().has_value();
        REQUIRE(f.editor.undo(load ? makeTriangle() : nullptr).has_value());
        CHECK(snapshot(f.scene) == states.back());
        CHECK(f.mirror.matches(f.scene));
    }
    CHECK_FALSE(f.editor.undo().has_value());
    CHECK(f.scene.meshes().size() == 1);
}

TEST_CASE("A deleted mesh comes back with all its instances in one step", "[editor][undo]") {
    Fixture f;
    const AddedMesh lucy = f.addMesh("lucy");
    (void)f.add("cube");
    (void)f.editor.addInstance(lucy.mesh.id, "statue");
    (void)f.editor.changePosition(lucy.instance.id, {1, 2, 3}, ChangeMode::Set);
    const State before = snapshot(f.scene);
    f.mirror.calls.clear();
    CHECK(f.editor.remove(lucy.mesh.id)->instances == 2);
    CHECK(f.scene.instances().size() == 1);
    CHECK_FALSE(f.editor.resolve("statue").has_value());
    CHECK(f.editor.undo(makeTriangle())->what == "delete mesh lucy (#1) with 2 instances");
    CHECK(snapshot(f.scene) == before);
    CHECK(f.mirror.calls == std::vector<std::string>{"remove mesh", "add mesh", "add instances"});
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("The geometry is released with the mesh", "[editor][undo]") {
    Fixture f;
    AddedMesh added = f.addMesh("a");
    const MeshId mesh = added.mesh.id;
    const InstanceId id = added.instance.id;
    const std::weak_ptr<const Mesh> geometry = added.mesh.geometry;
    added.mesh.geometry.reset();
    // Every kind of history entry.
    (void)f.editor.changePosition(id, {1, 2, 3}, ChangeMode::Set);
    (void)f.editor.setMatrix(id, skewed(f.instance(id)));
    (void)f.editor.rename(id, "b");
    (void)f.editor.rename(mesh, "c");
    (void)f.editor.addInstance(mesh);
    (void)f.editor.remove(id);
    CHECK_FALSE(f.editor.meshToUndo().has_value());
    CHECK_FALSE(geometry.expired());
    (void)f.editor.remove(mesh);
    CHECK(geometry.expired());

    CHECK(f.editor.meshToUndo() == kSource);
    const auto steps = f.editor.undoSteps();
    CHECK_FALSE(f.editor.undo().has_value());  // without the geometry
    CHECK(f.editor.undoSteps() == steps);
    CHECK(f.scene.empty());
    const auto undone = f.editor.undo(makeTriangle());
    REQUIRE(undone.has_value());
    CHECK_FALSE(undone->changedSource.has_value());
    CHECK_FALSE(f.editor.meshToUndo().has_value());
    REQUIRE(f.editor.undo().has_value());
    CHECK(f.instance(id).name == "b");
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Undoing an added mesh releases it", "[editor][undo]") {
    Fixture f;
    AddedMesh added = f.addMesh("a");
    const std::weak_ptr<const Mesh> geometry = added.mesh.geometry;
    added.mesh.geometry.reset();
    CHECK(f.editor.undo()->what == "add mesh a (#1)");
    CHECK(geometry.expired());
    CHECK(f.scene.instances().empty());
}

TEST_CASE("Instances keep their place when the file has changed", "[editor][undo]") {
    Fixture f;
    const AddedMesh added = f.addMesh("a");
    const InstanceId id = added.instance.id;
    const Transform placed{.position = {1, 2, 3}, .rotation = {0, 90, 0}, .scale = {2, 2, 2}};
    (void)f.editor.changePosition(id, placed.position, ChangeMode::Set);
    (void)f.editor.changeRotation(id, placed.rotation, ChangeMode::Set);
    (void)f.editor.changeScale(id, placed.scale, ChangeMode::Set);
    (void)f.editor.setMatrix(id, skewed(f.instance(id)));
    const Transform skew = f.instance(id).transform;
    const InstanceId gone = f.editor.addInstance(added.mesh.id)->id;
    const InstanceId other = f.editor.addInstance(added.mesh.id)->id;
    (void)f.editor.remove(gone);
    (void)f.editor.remove(added.mesh.id);

    const auto undone = f.editor.undo(makeTriangle(40.0F));
    REQUIRE(undone.has_value());
    CHECK(undone->changedSource == kSource);
    const SplitPlacement split = splitPlacement(f.instance(id).placement, f.bounds(id));
    CHECK_FALSE(split.exact);
    CHECK(glm::length(split.transform.position - skew.position) < 1.0e-4F);
    CHECK(glm::length(split.transform.scale - skew.scale) < 1.0e-4F);
    const glm::mat4 initial = placementMatrix(Transform{}, f.bounds(id));
    CHECK(f.instance(other).placement == initial);
    CHECK(f.mirror.matches(f.scene));

    // Older entries of the history are for the new content too.
    REQUIRE(f.editor.undo().has_value());  // the deleted instance
    CHECK(f.instance(gone).placement == initial);
    (void)f.editor.undo();  // the two added ones
    (void)f.editor.undo();
    (void)f.editor.undo();  // the matrix
    CHECK(f.instance(id).transform == placed);
    CHECK(f.instance(id).placement == placementMatrix(placed, f.bounds(id)));
    while (f.editor.undoSteps() > 1) {
        (void)f.editor.undo();
    }
    CHECK(f.instance(id).placement == initial);
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("When the renderer refuses a deleted mesh, undo can be repeated", "[editor][undo]") {
    Fixture f;
    const AddedMesh added = f.addMesh("a");
    (void)f.editor.changePosition(added.instance.id, {1, 0, 0}, ChangeMode::Set);
    (void)f.editor.remove(added.mesh.id);
    for (const char* call : {"add mesh", "add instances"}) {
        f.mirror.failingCall = call;
        CHECK_FALSE(f.editor.undo(makeTriangle(40.0F)).has_value());
        CHECK(f.scene.empty());
        CHECK(f.mirror.meshes.empty());
        CHECK(f.editor.undoSteps() == 3);
    }
    f.mirror.failingCall.clear();
    CHECK_FALSE(f.editor.undo(makeTriangle())->changedSource.has_value());
    CHECK(f.instance(added.instance.id).transform.position == glm::vec3{1, 0, 0});
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Meshes with the same content have the same fingerprint", "[mesh]") {
    CHECK(fingerprint(*makeTriangle()) == fingerprint(*makeTriangle()));
    CHECK(fingerprint(*makeTriangle()) != fingerprint(*makeTriangle(4.5F)));
    CHECK(std::get<FileSource>(fileSource("a/../b.obj")).path ==
          std::filesystem::current_path() / "b.obj");
}

TEST_CASE("An id is never given again, also after undo", "[editor][undo]") {
    Fixture f;
    const InstanceId first = f.add("a");
    (void)f.editor.undo();
    CHECK(f.add("b") > first);
}

TEST_CASE("The history keeps the last 100 changes", "[editor][undo]") {
    Fixture f;
    const InstanceId id = f.add("a");
    for (int i = 1; i <= 105; ++i) {
        (void)f.editor.changePosition(id, {static_cast<float>(i), 0, 0}, ChangeMode::Set);
    }
    CHECK(f.editor.undoSteps() == 100);
    while (f.editor.undo().has_value()) {
    }
    CHECK(f.instance(id).transform.position.x == 5.0F);
}

TEST_CASE("When the renderer fails, scene and history stay as they were", "[editor]") {
    Fixture f;
    const AddedMesh added = f.addMesh("a");
    const MeshId mesh = added.mesh.id;
    const InstanceId id = added.instance.id;
    (void)f.editor.changePosition(id, {1, 0, 0}, ChangeMode::Set);
    const auto before = snapshot(f.scene);
    f.mirror.failing = true;
    CHECK_FALSE(f.editor.addMesh("b", makeTriangle(), kSource).has_value());
    CHECK_FALSE(f.editor.addInstance(mesh).has_value());
    CHECK_FALSE(f.editor.remove(id).has_value());
    CHECK_FALSE(f.editor.remove(mesh).has_value());
    CHECK_FALSE(f.editor.changeScale(id, {2, 2, 2}, ChangeMode::Set).has_value());
    CHECK(f.editor.undo().error().message == "out of memory");
    CHECK(snapshot(f.scene) == before);
    CHECK(f.editor.undoSteps() == 2);
    f.mirror.failing = false;
    f.mirror.failingCall = "add instances";  // the mesh must not stay
    CHECK_FALSE(f.editor.addMesh("b", makeTriangle(), kSource).has_value());
    f.mirror.failingCall.clear();
    CHECK(f.mirror.matches(f.scene));
    CHECK(f.editor.undo().has_value());
}
