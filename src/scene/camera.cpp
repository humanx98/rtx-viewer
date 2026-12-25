#include "scene/camera.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <string>

namespace rtx::scene {

namespace {

[[nodiscard]] glm::vec3 orbitDirection(float yaw, float pitch) {
    // Direction from target to eye.
    const float cp = std::cos(pitch);
    return glm::vec3{cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
}

[[nodiscard]] std::unexpected<core::Error> refuse(std::string why) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(why));
}

[[nodiscard]] std::expected<void, core::Error> checkPoint(const glm::vec3& point) {
    for (int i = 0; i < 3; ++i) {
        if (!(std::abs(point[i]) <= kLargestCoordinate)) {  // also NaN
            return refuse(
                std::format("The point is too far away; the limit is {:.0f}.", kLargestCoordinate));
        }
    }
    return {};
}

// The camera at exactly `eye`, looking towards `target` as far as the pitch allows.
[[nodiscard]] std::expected<CameraMove, core::Error>
aimed(const OrbitCamera& camera, const glm::vec3& eye, const glm::vec3& target) {
    const glm::vec3 offset = eye - target;
    const float distance = glm::length(offset);
    if (distance > kLargestDistance) {
        return refuse(std::format("The camera would be too far from the point it looks at; the "
                                  "limit is {:.0f}.",
                                  kLargestDistance));
    }
    CameraMove move{.camera = camera};
    // Straight above or below, any yaw is right: keep the present one.
    if (std::hypot(offset.x, offset.z) > distance * 1.0e-6F) {
        move.camera.yaw = std::atan2(offset.x, offset.z);
    }
    const float pitch = std::asin(std::clamp(offset.y / distance, -1.0F, 1.0F));
    move.camera.pitch = std::clamp(pitch, -OrbitCamera::kMaxPitch, OrbitCamera::kMaxPitch);
    move.pitchLimited = move.camera.pitch != pitch;
    move.camera.distance = distance;
    move.camera.target = move.pitchLimited
                             ? eye - distance * orbitDirection(move.camera.yaw, move.camera.pitch)
                             : target;
    return move;
}

}  // namespace

std::expected<CameraMove, core::Error> placedAt(const OrbitCamera& camera, const glm::vec3& eye) {
    if (auto checked = checkPoint(eye); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    if (glm::length(eye - camera.target) < kSmallestDistance) {
        CameraMove move{.camera = camera, .targetMoved = true};
        move.camera.target = eye - camera.distance * orbitDirection(camera.yaw, camera.pitch);
        return move;
    }
    return aimed(camera, eye, camera.target);
}

std::expected<CameraMove, core::Error> lookingAt(const OrbitCamera& camera,
                                                 const glm::vec3& point) {
    if (auto checked = checkPoint(point); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    if (glm::length(camera.eye() - point) < kSmallestDistance) {
        return refuse("The camera is at this point and cannot look at it.");
    }
    return aimed(camera, camera.eye(), point);
}

std::expected<CameraMove, core::Error> orbited(const OrbitCamera& camera, float right, float up) {
    constexpr float kMostDegrees = 36000.0F;
    if (!(std::abs(right) <= kMostDegrees) || !(std::abs(up) <= kMostDegrees)) {
        return refuse(
            std::format("The angle is too large; the limit is {:.0f} degrees.", kMostDegrees));
    }
    CameraMove move{.camera = camera};
    move.camera.yaw =
        std::remainder(camera.yaw + glm::radians(right), 2.0F * std::numbers::pi_v<float>);
    const float pitch = camera.pitch + glm::radians(up);
    move.camera.pitch = std::clamp(pitch, -OrbitCamera::kMaxPitch, OrbitCamera::kMaxPitch);
    move.pitchLimited = move.camera.pitch != pitch;
    return move;
}

std::expected<CameraMove, core::Error> atDistance(const OrbitCamera& camera, float factor) {
    CameraMove move{.camera = camera};
    move.camera.distance = camera.distance * factor;
    const bool possible =
        move.camera.distance >= kSmallestDistance && move.camera.distance <= kLargestDistance;
    if (!possible) {
        return refuse(std::format("The distance must be between {} and {:.0f}; it would be {:.6g}.",
                                  kSmallestDistance, kLargestDistance, move.camera.distance));
    }
    return move;
}

CameraMove viewedFrom(const OrbitCamera& camera, FixedView view) {
    CameraMove move{.camera = camera};
    move.camera.yaw = 0.0F;
    move.camera.pitch = 0.0F;
    switch (view) {
    case FixedView::Front:
        break;
    case FixedView::Back:
        move.camera.yaw = std::numbers::pi_v<float>;
        break;
    case FixedView::Left:
        move.camera.yaw = -std::numbers::pi_v<float> / 2.0F;
        break;
    case FixedView::Right:
        move.camera.yaw = std::numbers::pi_v<float> / 2.0F;
        break;
    case FixedView::Top:
        move.camera.pitch = OrbitCamera::kMaxPitch;
        move.pitchLimited = true;
        break;
    case FixedView::Bottom:
        move.camera.pitch = -OrbitCamera::kMaxPitch;
        move.pitchLimited = true;
        break;
    }
    return move;
}

std::expected<CameraMove, core::Error> framed(const OrbitCamera& camera, const Aabb& box,
                                              float aspect) {
    constexpr float kUsed = 0.9F;  // of the picture
    if (auto checked = checkPoint(box.center()); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    const glm::vec3 back = orbitDirection(camera.yaw, camera.pitch);
    const glm::vec3 right = camera.right();
    const glm::vec3 up = glm::cross(right, -back);
    const float tanY = std::tan(camera.fovY * 0.5F) * kUsed;
    const float tanX = tanY * (aspect > 0.0F ? aspect : 1.0F);
    float distance = kSmallestDistance;
    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec3 side{(corner & 1) != 0 ? 0.5F : -0.5F, (corner & 2) != 0 ? 0.5F : -0.5F,
                             (corner & 4) != 0 ? 0.5F : -0.5F};
        const glm::vec3 offset = side * box.extent();
        // How far in front of the corner the camera has to be.
        const float needed = std::max(std::abs(glm::dot(offset, right)) / tanX,
                                      std::abs(glm::dot(offset, up)) / tanY);
        distance = std::max(distance, glm::dot(offset, back) +
                                          std::max(needed, 2.0F * OrbitCamera::kNearPlane));
    }
    if (distance > kLargestDistance) {
        return refuse("The object is too large to be shown as a whole.");
    }
    CameraMove move{.camera = camera};
    move.camera.target = box.center();
    move.camera.distance = distance;
    return move;
}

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

glm::mat4 OrbitCamera::projection(float aspect, float shift) const {
    const float safeAspect = aspect > 0.0F ? aspect : 1.0F;
    glm::mat4 proj = glm::perspective(fovY, safeAspect, kNearPlane, kFarPlane);
    proj[1][1] *= -1.0F;  // Vulkan: NDC y points down
    proj[2][0] = -shift;  // times z, and w is -z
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
