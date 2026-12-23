#include "scene/bounds.hpp"
#include "scene/transform.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>

using namespace rtx::scene;
using Catch::Matchers::WithinAbs;

namespace {

// Off-centre and not a cube, so that a wrong pivot or axis shows.
constexpr Aabb kBounds{.min = {10.0F, -4.0F, 2.0F}, .max = {14.0F, 4.0F, 3.0F}};

void checkClose(const glm::vec3& a, const glm::vec3& b, double tolerance = 1.0e-4) {
    INFO("(" << a.x << ' ' << a.y << ' ' << a.z << ") vs (" << b.x << ' ' << b.y << ' ' << b.z
             << ")");
    CHECK_THAT(a.x, WithinAbs(b.x, tolerance));
    CHECK_THAT(a.y, WithinAbs(b.y, tolerance));
    CHECK_THAT(a.z, WithinAbs(b.z, tolerance));
}

glm::vec3 apply(const glm::mat4& m, const glm::vec3& p) {
    return glm::vec3{m * glm::vec4{p, 1.0F}};
}

}  // namespace

TEST_CASE("The default transform is the normalizing placement", "[transform]") {
    const glm::mat4 placement = placementMatrix({}, kBounds);
    const glm::mat4 expected = normalizationMatrix(kBounds);
    for (int c = 0; c < 4; ++c) {
        checkClose(glm::vec3{placement[c]}, glm::vec3{expected[c]}, 1.0e-6);
    }
}

TEST_CASE("The position is where the centre goes, whatever rotation and scale are", "[transform]") {
    const Transform transform{
        .position = {1.0F, 2.0F, 3.0F}, .rotation = {30.0F, 40.0F, 50.0F}, .scale = {2, 3, 4}};
    checkClose(apply(placementMatrix(transform, kBounds), kBounds.center()), transform.position);
}

TEST_CASE("Rotation is counter-clockwise around the scene axes, X then Y then Z", "[transform]") {
    const auto rotated = [](const glm::vec3& degrees, const glm::dvec3& v) {
        return glm::vec3{rotationMatrix(degrees) * v};
    };
    CHECK(rotated({90, 0, 0}, {0, 1, 0}) == glm::vec3{0, 0, 1});
    CHECK(rotated({0, 90, 0}, {0, 0, 1}) == glm::vec3{1, 0, 0});
    CHECK(rotated({0, 0, 90}, {1, 0, 0}) == glm::vec3{0, 1, 0});
    // Y goes to Z by the first and to X by the second rotation.
    CHECK(rotated({90, 90, 0}, {0, 1, 0}) == glm::vec3{1, 0, 0});
}

TEST_CASE("Angles describe the rotation they were taken from", "[transform]") {
    const float x = GENERATE(-170.0F, -90.0F, 0.0F, 33.0F, 180.0F);
    const float y = GENERATE(-120.0F, -90.0F, -10.0F, 0.0F, 90.0F, 179.0F);
    const float z = GENERATE(-45.0F, 0.0F, 90.0F, 135.0F);
    const glm::dmat3 rotation = rotationMatrix({x, y, z});
    const glm::dmat3 again = rotationMatrix(rotationAngles(rotation, 1.0e-5));
    for (int c = 0; c < 3; ++c) {
        checkClose(glm::vec3{again[c]}, glm::vec3{rotation[c]}, 1.0e-5);
    }
}

TEST_CASE("The simplest angles are chosen", "[transform]") {
    CHECK(rotationAngles(rotationMatrix({0, 120, 0}), 1.0e-5) == glm::vec3{0, 120, 0});
    CHECK(rotationAngles(rotationMatrix({0, 180, 0}), 1.0e-5) == glm::vec3{0, 180, 0});
    CHECK(rotationAngles(rotationMatrix({0, 90, 0}), 1.0e-5) == glm::vec3{0, 90, 0});
    CHECK(rotationAngles(rotationMatrix({0, 270, 0}), 1.0e-5) == glm::vec3{0, -90, 0});
}

TEST_CASE("Splitting a placement gives the transform back", "[transform]") {
    const Transform transform{.position = {-3.0F, 0.5F, 20.0F},
                              .rotation = {10.0F, -20.0F, 35.0F},
                              .scale = {0.5F, 2.0F, 7.0F}};
    const SplitPlacement split = splitPlacement(placementMatrix(transform, kBounds), kBounds);
    CHECK(split.exact);
    checkClose(split.transform.position, transform.position);
    checkClose(split.transform.rotation, transform.rotation, 1.0e-3);
    checkClose(split.transform.scale, transform.scale);
}

TEST_CASE("A mirrored placement has a negative scale", "[transform]") {
    const glm::mat4 placement =
        placementMatrix({.position = {}, .rotation = {}, .scale = {-2, 1, 1}}, kBounds);
    const SplitPlacement split = splitPlacement(placement, kBounds);
    CHECK(split.exact);
    checkClose(split.transform.scale, {-2, 1, 1});
    checkClose(split.transform.rotation, {0, 0, 0});
}

TEST_CASE("Skew is noticed, and the position is still exact", "[transform]") {
    glm::mat4 placement =
        placementMatrix({.position = {1, 2, 3}, .rotation = {}, .scale = {1, 1, 1}}, kBounds);
    placement[1].x = 0.1F;
    const SplitPlacement split = splitPlacement(placement, kBounds);
    CHECK_FALSE(split.exact);
    checkClose(split.transform.position, apply(placement, kBounds.center()));
}

TEST_CASE("Rotating and scaling a matrix keeps the centre and the skew", "[transform]") {
    glm::mat4 placement = placementMatrix({}, kBounds);
    placement[1].x = 0.1F;
    const glm::vec3 center = apply(placement, kBounds.center());

    const glm::mat4 rotated = rotatedPlacement(placement, {0, 0, 90}, kBounds);
    checkClose(apply(rotated, kBounds.center()), center);
    CHECK_FALSE(splitPlacement(rotated, kBounds).exact);
    checkClose(glm::vec3{rotated[1]}, {-placement[1].y, placement[1].x, placement[1].z});

    const glm::mat4 scaled = scaledPlacement(placement, {1, 2, 1}, kBounds);
    checkClose(apply(scaled, kBounds.center()), center);
    checkClose(glm::vec3{scaled[1]}, 2.0F * glm::vec3{placement[1]});
}

TEST_CASE("The box in the scene is that of the vertices, not of the turned box", "[transform]") {
    Mesh mesh;
    mesh.positions = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {50, 50, 50}};  // the last one is unused
    mesh.indices = {0, 1, 2};
    const glm::mat4 turned{glm::dmat4{rotationMatrix({0, 0, 45})}};
    const Aabb box = transformedBounds(mesh, turned);
    const float half = std::sqrt(0.5F);
    checkClose(box.min, {-half, -half, 0});
    checkClose(box.max, {half, half, 0});
}
