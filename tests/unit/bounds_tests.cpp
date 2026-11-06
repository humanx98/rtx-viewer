#include "scene/bounds.hpp"
#include "scene/mesh.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>

#include <array>
#include <limits>

using Catch::Approx;
using rtx::scene::Aabb;
using rtx::scene::computeAabb;
using rtx::scene::Mesh;
using rtx::scene::normalizationMatrix;

namespace {

Mesh boxMesh(glm::vec3 lo, glm::vec3 hi) {
    Mesh mesh;
    mesh.positions = {
        {lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
        {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z},
    };
    mesh.indices = {4, 5, 6, 4, 6, 7, 1, 0, 3, 1, 3, 2, 0, 4, 7, 0, 7, 3,
                    5, 1, 2, 5, 2, 6, 7, 6, 2, 7, 2, 3, 0, 1, 5, 0, 5, 4};
    return mesh;
}

Aabb transformedBounds(const Aabb& bounds, const glm::mat4& m) {
    constexpr float kInf = std::numeric_limits<float>::infinity();
    Aabb out{.min = glm::vec3{kInf}, .max = glm::vec3{-kInf}};
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner{(i & 1) != 0 ? bounds.max.x : bounds.min.x,
                               (i & 2) != 0 ? bounds.max.y : bounds.min.y,
                               (i & 4) != 0 ? bounds.max.z : bounds.min.z};
        const glm::vec3 p = glm::vec3{m * glm::vec4{corner, 1.0F}};
        out.min = glm::min(out.min, p);
        out.max = glm::max(out.max, p);
    }
    return out;
}

}  // namespace

TEST_CASE("computeAabb covers only the vertices referenced by indices", "[bounds]") {
    Mesh mesh;
    mesh.positions = {{0.0F, 0.0F, 0.0F},
                      {1.0F, 2.0F, 3.0F},
                      {-5.0F, -5.0F, -5.0F},
                      {100.0F, 100.0F, 100.0F}};  // last vertex unreferenced
    mesh.indices = {0, 1, 2};

    const Aabb box = computeAabb(mesh);
    CHECK(box.min == glm::vec3{-5.0F, -5.0F, -5.0F});
    CHECK(box.max == glm::vec3{1.0F, 2.0F, 3.0F});
    CHECK(box.center() == glm::vec3{-2.0F, -1.5F, -1.0F});
    CHECK(box.largestExtent() == Approx(8.0F));
}

TEST_CASE("computeAabb of an empty mesh is empty", "[bounds]") {
    const Aabb box = computeAabb(Mesh{});
    CHECK(box.largestExtent() == Approx(0.0F));
}

TEST_CASE("normalizationMatrix centers and scales the largest extent to [-1, 1]", "[bounds]") {
    const Aabb bounds{.min = {100000.0F, 200000.0F, 300000.0F},
                      .max = {101000.0F, 200500.0F, 300250.0F}};
    const glm::mat4 m = normalizationMatrix(bounds);

    const glm::vec3 center = glm::vec3{m * glm::vec4{bounds.center(), 1.0F}};
    CHECK(center.x == Approx(0.0F).margin(1e-3F));
    CHECK(center.y == Approx(0.0F).margin(1e-3F));
    CHECK(center.z == Approx(0.0F).margin(1e-3F));

    const Aabb out = transformedBounds(bounds, m);
    CHECK(out.min.x == Approx(-1.0F).margin(1e-3F));
    CHECK(out.max.x == Approx(1.0F).margin(1e-3F));
    // Uniform scale: aspect preserved (y extent 500 / 1000 = 0.5 of x, z = 0.25).
    CHECK(out.min.y == Approx(-0.5F).margin(1e-3F));
    CHECK(out.max.y == Approx(0.5F).margin(1e-3F));
    CHECK(out.min.z == Approx(-0.25F).margin(1e-3F));
    CHECK(out.max.z == Approx(0.25F).margin(1e-3F));
}

TEST_CASE("normalizationMatrix works for a tiny mesh", "[bounds]") {
    const Aabb bounds{.min = {0.0F, 0.0F, 0.0F}, .max = {0.0001F, 0.00005F, 0.00002F}};
    const Aabb out = transformedBounds(bounds, normalizationMatrix(bounds));
    CHECK(out.min.x == Approx(-1.0F).margin(1e-4F));
    CHECK(out.max.x == Approx(1.0F).margin(1e-4F));
    CHECK(out.max.y == Approx(0.5F).margin(1e-3F));
}

TEST_CASE("normalizationMatrix handles a flat mesh", "[bounds]") {
    const Aabb bounds{.min = {-2.0F, -1.0F, 0.0F}, .max = {2.0F, 1.0F, 0.0F}};
    const Aabb out = transformedBounds(bounds, normalizationMatrix(bounds));
    CHECK(out.min.x == Approx(-1.0F));
    CHECK(out.max.x == Approx(1.0F));
    CHECK(out.min.y == Approx(-0.5F));
    CHECK(out.max.y == Approx(0.5F));
    CHECK(out.min.z == Approx(0.0F));
    CHECK(out.max.z == Approx(0.0F));
}

TEST_CASE("normalizationMatrix leaves the mesh data unchanged", "[bounds]") {
    const Mesh mesh = boxMesh({10.0F, 10.0F, 10.0F}, {30.0F, 20.0F, 15.0F});
    const Mesh copy = mesh;
    const Aabb bounds = computeAabb(mesh);
    (void)normalizationMatrix(bounds);
    CHECK(mesh.positions == copy.positions);
    CHECK(mesh.indices == copy.indices);
}
