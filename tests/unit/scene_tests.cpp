#include "scene/bounds.hpp"
#include "scene/mesh.hpp"
#include "scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>

using rtx::scene::Mesh;
using rtx::scene::Scene;

namespace {

std::shared_ptr<const Mesh> triangle(float offset) {
    auto mesh = std::make_shared<Mesh>();
    mesh->positions = {{offset, 0.0F, 0.0F}, {offset + 2.0F, 0.0F, 0.0F}, {offset, 1.0F, 0.0F}};
    mesh->indices = {0, 1, 2};
    return mesh;
}

}  // namespace

TEST_CASE("Scene starts empty", "[scene]") {
    const Scene scene;
    CHECK(scene.empty());
    CHECK(scene.size() == 0);
    CHECK(scene.objects().empty());
}

TEST_CASE("Scene::add appends objects in insertion order with unique increasing ids", "[scene]") {
    Scene scene;
    // The returned reference is valid only until the next add; copy the ids.
    const auto aId = scene.add("a.obj", triangle(0.0F)).id;
    const auto bId = scene.add("b.obj", triangle(10.0F)).id;

    REQUIRE(scene.size() == 2);
    CHECK(scene.objects()[0].name == "a.obj");
    CHECK(scene.objects()[1].name == "b.obj");
    CHECK(aId != bId);
    CHECK(aId < bId);
    CHECK(scene.objects()[0].id == aId);
    CHECK(scene.objects()[1].id == bId);
}

TEST_CASE("Scene::add computes bounds and the normalizing placement", "[scene]") {
    Scene scene;
    auto mesh = triangle(5.0F);
    const auto& object = scene.add("t.obj", mesh);

    const auto expectedBounds = rtx::scene::computeAabb(*mesh);
    CHECK(object.bounds.min == expectedBounds.min);
    CHECK(object.bounds.max == expectedBounds.max);
    CHECK(object.placement == rtx::scene::normalizationMatrix(expectedBounds));
    CHECK(object.mesh == mesh);
}

TEST_CASE("Scene keeps every added object", "[scene]") {
    Scene scene;
    (void)scene.add("one.obj", triangle(0.0F));
    (void)scene.add("two.obj", triangle(1.0F));
    (void)scene.add("three.obj", triangle(2.0F));
    CHECK(scene.size() == 3);
    CHECK(scene.objects()[2].name == "three.obj");
}
