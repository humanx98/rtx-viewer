#include "render/renderer.hpp"
#include "scene/camera.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>

using Catch::Approx;
using rtx::scene::CameraController;
using rtx::scene::CameraInput;
using rtx::scene::OrbitCamera;

namespace {

bool approxEqual(const glm::vec3& a, const glm::vec3& b, float eps = 1e-4F) {
    return std::abs(a.x - b.x) < eps && std::abs(a.y - b.y) < eps && std::abs(a.z - b.z) < eps;
}

bool approxIdentity(const glm::mat4& m, float eps = 1e-4F) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            const float expected = (c == r) ? 1.0F : 0.0F;
            if (std::abs(m[c][r] - expected) > eps) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace

// ---- default view (User Story 1) --------------------------------------------------------------

TEST_CASE("OrbitCamera::reset restores the default viewpoint", "[camera]") {
    OrbitCamera camera;
    camera.target = {3.0F, 4.0F, 5.0F};
    camera.yaw = 1.0F;
    camera.pitch = -1.0F;
    camera.reset(1.0F);

    CHECK(camera.target == glm::vec3{0.0F});
    CHECK(camera.yaw == Approx(glm::radians(45.0F)));
    CHECK(camera.pitch == Approx(glm::radians(30.0F)));
    CHECK(camera.fovY == Approx(glm::radians(45.0F)));
    const float expectedDistance = std::sqrt(3.0F) / std::sin(glm::radians(45.0F) * 0.5F);
    CHECK(camera.distance == Approx(expectedDistance).epsilon(1e-4));
    CHECK(camera.distance == Approx(4.526F).epsilon(1e-3));
}

TEST_CASE("Default view shows the whole [-1, 1] cube for several aspect ratios", "[camera]") {
    for (const float aspect : {0.5F, 1.0F, 2.0F}) {
        OrbitCamera camera;
        camera.reset(aspect);
        const glm::mat4 viewProj = camera.projection(aspect) * camera.view();
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 corner{(i & 1) != 0 ? 1.0F : -1.0F, (i & 2) != 0 ? 1.0F : -1.0F,
                                   (i & 4) != 0 ? 1.0F : -1.0F};
            const glm::vec4 clip = viewProj * glm::vec4{corner, 1.0F};
            REQUIRE(clip.w > 0.0F);
            const glm::vec3 ndc = glm::vec3{clip} / clip.w;
            INFO("aspect " << aspect << " corner " << i);
            CHECK(ndc.x >= -1.0F);
            CHECK(ndc.x <= 1.0F);
            CHECK(ndc.y >= -1.0F);
            CHECK(ndc.y <= 1.0F);
            CHECK(ndc.z >= 0.0F);
            CHECK(ndc.z <= 1.0F);
        }
    }
}

TEST_CASE("makeCameraData returns exact inverses with the Vulkan Y flip", "[camera]") {
    OrbitCamera camera;
    camera.reset(16.0F / 9.0F);
    const auto data = rtx::render::makeCameraData(camera, 16.0F / 9.0F);

    CHECK(approxIdentity(data.viewInverse * camera.view()));
    CHECK(approxIdentity(data.projInverse * camera.projection(16.0F / 9.0F)));
    CHECK(camera.projection(1.0F)[1][1] < 0.0F);  // Y flipped
}

TEST_CASE("OrbitCamera basis vectors are consistent", "[camera]") {
    OrbitCamera camera;
    camera.reset();
    CHECK(approxEqual(camera.forward(), glm::normalize(camera.target - camera.eye())));
    CHECK(glm::length(camera.right()) == Approx(1.0F));
    CHECK(glm::dot(camera.forward(), camera.right()) == Approx(0.0F).margin(1e-5F));
    CHECK(camera.right().y == Approx(0.0F).margin(1e-5F));
}

// ---- controller (User Story 2) ----------------------------------------------------------------

TEST_CASE("Horizontal drag changes yaw by 0.005 rad per pixel and keeps the target", "[camera]") {
    OrbitCamera camera;
    camera.reset();
    const float yaw0 = camera.yaw;
    const glm::vec3 target0 = camera.target;
    CameraInput input;
    input.dragDelta = {100.0F, 0.0F};
    CameraController::update(camera, input, 0.016F);
    CHECK(std::abs(camera.yaw - yaw0) == Approx(0.5F));
    CHECK(camera.target == target0);
}

TEST_CASE("Vertical drag changes pitch and never flips over the poles", "[camera]") {
    OrbitCamera camera;
    camera.reset();
    const float pitch0 = camera.pitch;
    CameraInput input;
    input.dragDelta = {0.0F, 10.0F};
    CameraController::update(camera, input, 0.016F);
    CHECK(camera.pitch != pitch0);

    input.dragDelta = {0.0F, 100000.0F};
    CameraController::update(camera, input, 0.016F);
    CHECK(camera.pitch <= glm::radians(89.0F) + 1e-6F);
    CHECK(camera.pitch >= -glm::radians(89.0F) - 1e-6F);
    input.dragDelta = {0.0F, -100000.0F};
    CameraController::update(camera, input, 0.016F);
    CHECK(camera.pitch <= glm::radians(89.0F) + 1e-6F);
    CHECK(camera.pitch >= -glm::radians(89.0F) - 1e-6F);
}

TEST_CASE("W moves eye and target forward by 1.5 units per second", "[camera]") {
    OrbitCamera camera;
    camera.reset();
    const glm::vec3 eye0 = camera.eye();
    const glm::vec3 target0 = camera.target;
    const glm::vec3 fwd = camera.forward();
    CameraInput input;
    input.forward = true;
    CameraController::update(camera, input, 1.0F);
    CHECK(approxEqual(camera.target, target0 + fwd * 1.5F));
    CHECK(approxEqual(camera.eye(), eye0 + fwd * 1.5F));
}

TEST_CASE("S moves backward, A and D move along the right vector", "[camera]") {
    OrbitCamera camera;
    camera.reset();
    const glm::vec3 target0 = camera.target;
    const glm::vec3 fwd = camera.forward();
    const glm::vec3 right = camera.right();

    CameraInput back;
    back.back = true;
    CameraController::update(camera, back, 1.0F);
    CHECK(approxEqual(camera.target, target0 - fwd * 1.5F));

    camera.reset();
    CameraInput left;
    left.left = true;
    CameraController::update(camera, left, 1.0F);
    CHECK(approxEqual(camera.target, target0 - right * 1.5F));

    camera.reset();
    CameraInput rightInput;
    rightInput.right = true;
    CameraController::update(camera, rightInput, 1.0F);
    CHECK(approxEqual(camera.target, target0 + right * 1.5F));
    CHECK(glm::dot(right, fwd) == Approx(0.0F).margin(1e-5F));
}

TEST_CASE("Movement is frame-rate independent", "[camera]") {
    OrbitCamera a;
    a.reset();
    OrbitCamera b = a;
    CameraInput input;
    input.forward = true;
    input.right = true;
    CameraController::update(a, input, 1.0F);
    CameraController::update(b, input, 0.5F);
    CameraController::update(b, input, 0.5F);
    CHECK(approxEqual(a.target, b.target, 1e-4F));
}

TEST_CASE("Zero input leaves the camera unchanged", "[camera]") {
    OrbitCamera camera;
    camera.reset();
    const OrbitCamera before = camera;
    CameraController::update(camera, CameraInput{}, 0.016F);
    CHECK(camera.target == before.target);
    CHECK(camera.yaw == before.yaw);
    CHECK(camera.pitch == before.pitch);
    CHECK(camera.distance == before.distance);
}
