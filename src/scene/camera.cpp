#include "scene/camera.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rtx::scene {

namespace {

[[nodiscard]] glm::vec3 orbitDirection(float yaw, float pitch) {
    // Direction from target to eye.
    const float cp = std::cos(pitch);
    return glm::vec3{cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
}

}  // namespace

void OrbitCamera::reset(float aspect) {
    target = glm::vec3{0.0F};
    yaw = kDefaultYaw;
    pitch = kDefaultPitch;
    fovY = kDefaultFovY;

    // Fit the bounding sphere (radius sqrt(3)) of the [-1, 1] cube into the smaller of the
    // vertical and horizontal fields of view.
    const float safeAspect = aspect > 0.0F ? aspect : 1.0F;
    const float halfFovY = fovY * 0.5F;
    const float halfFovX = std::atan(std::tan(halfFovY) * safeAspect);
    const float halfFov = std::min(halfFovY, halfFovX);
    const float radius = std::numbers::sqrt3_v<float>;
    distance = radius / std::sin(halfFov);
}

glm::vec3 OrbitCamera::eye() const {
    return target + distance * orbitDirection(yaw, pitch);
}

glm::vec3 OrbitCamera::forward() const {
    return glm::normalize(target - eye());
}

glm::vec3 OrbitCamera::right() const {
    return glm::normalize(glm::cross(forward(), kWorldUp));
}

glm::mat4 OrbitCamera::view() const {
    return glm::lookAt(eye(), target, kWorldUp);
}

glm::mat4 OrbitCamera::projection(float aspect) const {
    const float safeAspect = aspect > 0.0F ? aspect : 1.0F;
    glm::mat4 proj = glm::perspective(fovY, safeAspect, kNearPlane, kFarPlane);
    proj[1][1] *= -1.0F;  // Vulkan: NDC y points down
    return proj;
}

void CameraController::update(OrbitCamera& camera, const CameraInput& input, float dtSeconds) {
    camera.yaw -= input.dragDelta.x * kRadiansPerPixel;
    camera.pitch += input.dragDelta.y * kRadiansPerPixel;
    camera.pitch = std::clamp(camera.pitch, -OrbitCamera::kMaxPitch, OrbitCamera::kMaxPitch);

    glm::vec3 move{0.0F};
    if (input.forward) {
        move += camera.forward();
    }
    if (input.back) {
        move -= camera.forward();
    }
    if (input.right) {
        move += camera.right();
    }
    if (input.left) {
        move -= camera.right();
    }
    if (move != glm::vec3{0.0F}) {
        // Target and eye move together: the eye is derived from the target.
        camera.target += glm::normalize(move) * (kUnitsPerSecond * dtSeconds);
    }
}

}  // namespace rtx::scene
