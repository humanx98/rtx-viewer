#include "fake_mirror.hpp"
#include "scene/bounds.hpp"
#include "scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace rtx::scene;

namespace {

SceneMesh mesh(std::uint32_t id, const std::string& name) {
    return makeMesh(MeshId{id}, name, makeTriangle(), kSource);
}

}  // namespace

TEST_CASE("A scene starts empty", "[scene]") {
    const Scene scene;
    CHECK(scene.empty());
    CHECK(scene.meshes().empty());
    CHECK(scene.instances().empty());
}

TEST_CASE("A mesh has bounds and fingerprint, an instance the normalizing placement", "[scene]") {
    const auto geometry = makeTriangle();
    const SceneMesh made = makeMesh(MeshId{1}, "a", geometry, kSource);
    CHECK(made.geometry == geometry);
    CHECK(made.bounds.max == computeAabb(*geometry).max);
    CHECK(made.fingerprint == fingerprint(*geometry));
    const SceneInstance instance = makeInstance(InstanceId{2}, "a_1", made);
    CHECK(instance.mesh == made.id);
    CHECK(instance.placement == normalizationMatrix(made.bounds));
    CHECK(instance.transform == Transform{});
}

TEST_CASE("Meshes and instances are kept in the order of their ids", "[scene]") {
    Scene scene;
    scene.insert(mesh(5, "b"));
    scene.insert(mesh(1, "a"));
    scene.insert(makeInstance(InstanceId{7}, "a_2", *scene.find(MeshId{1})));
    scene.insert(makeInstance(InstanceId{2}, "a_1", *scene.find(MeshId{1})));
    scene.insert(makeInstance(InstanceId{6}, "b_1", *scene.find(MeshId{5})));
    CHECK(scene.meshes()[0].name == "a");
    CHECK(scene.meshes()[1].name == "b");
    CHECK(scene.instances()[0].name == "a_1");
    CHECK(scene.instances()[2].name == "a_2");
    REQUIRE(scene.instancesOf(MeshId{1}).size() == 2);
    CHECK(scene.instancesOf(MeshId{1})[1].id == InstanceId{7});
    CHECK(scene.nextId() == 8);
}

TEST_CASE("Removing an instance keeps the mesh, removing a mesh takes its instances", "[scene]") {
    Scene scene;
    scene.insert(mesh(1, "a"));
    scene.insert(mesh(3, "b"));
    scene.insert(makeInstance(InstanceId{2}, "a_1", *scene.find(MeshId{1})));
    scene.insert(makeInstance(InstanceId{4}, "b_1", *scene.find(MeshId{3})));
    CHECK(scene.remove(InstanceId{4}));
    CHECK_FALSE(scene.remove(InstanceId{4}));
    CHECK(scene.find(MeshId{3}) != nullptr);
    CHECK(scene.remove(MeshId{1}));
    CHECK_FALSE(scene.remove(MeshId{1}));
    CHECK(scene.instances().empty());
    CHECK(scene.nextId() == 5);  // ids are not used again
}

TEST_CASE("Meshes and instances are found by name and replaced by id", "[scene]") {
    Scene scene;
    scene.insert(mesh(1, "Lucy"));
    SceneInstance instance = makeInstance(InstanceId{2}, "Lucy_1", *scene.find(MeshId{1}));
    scene.insert(instance);
    CHECK(scene.findMesh("lucy")->id == MeshId{1});
    CHECK(scene.findMesh("lucy_1") == nullptr);
    CHECK(scene.findInstance("lucy_1")->id == InstanceId{2});
    instance.name = "statue";
    CHECK(scene.replace(instance));
    CHECK(scene.findInstance("statue") != nullptr);
    instance.id = InstanceId{99};
    CHECK_FALSE(scene.replace(instance));
    CHECK(scene.rename(MeshId{1}, "angel"));
    CHECK(scene.findMesh("angel") != nullptr);
    CHECK_FALSE(scene.rename(MeshId{2}, "angel"));
}
