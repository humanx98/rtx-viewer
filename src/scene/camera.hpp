#pragma once

#include "core/error.hpp"
#include "scene/mesh.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <expected>

namespace rtx::scene {

// Orbit camera: orbits around `target` at `distance`, with yaw around the world up axis (+Y)
// and pitch clamped to [-89 deg, 89 deg]. No physical parameters.
struct OrbitCamera {
    glm::vec3 target{0.0F};
    float distance{1.0F};
    float yaw{0.0F};    // radians
    float pitch{0.0F};  // radians, clamped
    float fovY{0.0F};   // radians, fixed

    static constexpr float kDefaultFovY = glm::radians(45.0F);
    static constexpr float kDefaultYaw = glm::radians(45.0F);
    static constexpr float kDefaultPitch = glm::radians(30.0F);
    static constexpr float kMaxPitch = glm::radians(89.0F);
    static constexpr float kNearPlane = 0.01F;
    static constexpr float kFarPlane = 100.0F;
    static constexpr glm::vec3 kWorldUp{0.0F, 1.0F, 0.0F};

    // Default viewpoint: looks at the origin and shows the whole [-1, 1] cube for the given
    // viewport aspect ratio (width / height).
    void reset(float aspect = 1.0F);

    [[nodiscard]] glm::vec3 eye() const;
    [[nodiscard]] glm::vec3 forward() const;  // unit vector from eye towards target
    [[nodiscard]] glm::vec3 right() const;    // unit vector perpendicular to forward and up
    [[nodiscard]] glm::mat4 view() const;
    // Perspective projection for Vulkan (depth 0..1, Y flipped so that NDC y=-1 is the top row).
    // `shift` moves the picture sideways without turning the camera, like a shift lens: the target
    // is then at NDC x = shift (specs/015-viewer-ui/research.md, R1).
    [[nodiscard]] glm::mat4 projection(float aspect, float shift = 0.0F) const;

    [[nodiscard]] bool operator==(const OrbitCamera&) const noexcept = default;
};

// --- Camera operations (specs/013-viewer-control/research.md, R5). They return the new camera. ---

enum class FixedView : std::uint8_t { Front, Back, Left, Right, Top, Bottom };

struct CameraMove {
    OrbitCamera camera;
    // More than kMaxPitch was asked for.
    bool pitchLimited{false};
    // placedAt(): the point was the target, which therefore moved along.
    bool targetMoved{false};
};

inline constexpr float kSmallestDistance = 0.01F;
inline constexpr float kLargestDistance = 5.0e5F;
inline constexpr float kLargestCoordinate = 1.0e6F;

// The same target from another point. The position is exact; a limited pitch moves the target.
[[nodiscard]] std::expected<CameraMove, core::Error> placedAt(const OrbitCamera& camera,
                                                              const glm::vec3& eye);
// Another target from the same position.
[[nodiscard]] std::expected<CameraMove, core::Error> lookingAt(const OrbitCamera& camera,
                                                               const glm::vec3& point);
// Around the target: the camera goes to its right and up. Degrees.
[[nodiscard]] std::expected<CameraMove, core::Error> orbited(const OrbitCamera& camera, float right,
                                                             float up);
// `factor` times as far from the target.
[[nodiscard]] std::expected<CameraMove, core::Error> atDistance(const OrbitCamera& camera,
                                                                float factor);
// The same target and distance.
[[nodiscard]] CameraMove viewedFrom(const OrbitCamera& camera, FixedView view);
// From the same direction, so that all of `box` is in a picture of this aspect ratio.
[[nodiscard]] std::expected<CameraMove, core::Error> framed(const OrbitCamera& camera,
                                                            const Aabb& box, float aspect);

// Per-frame camera input gathered by the UI. Zeroed when the viewport panel is neither hovered
// nor focused, and while a model is loading.
struct CameraInput {
    glm::vec2 dragDelta{0.0F};  // pixels, only while the left mouse button is held
    bool forward{false};        // W
    bool back{false};           // S
    bool left{false};           // A
    bool right{false};          // D

    [[nodiscard]] bool any() const noexcept {
        return forward || back || left || right || dragDelta.x != 0.0F || dragDelta.y != 0.0F;
    }
};

class CameraController {
public:
    static constexpr float kRadiansPerPixel = 0.005F;
    static constexpr float kUnitsPerSecond = 1.5F;

    // Applies drag (orbit) and WASD (translation of target and eye together) for a frame of
    // `dtSeconds`. Frame-rate independent.
    static void update(OrbitCamera& camera, const CameraInput& input, float dtSeconds);
};

}  // namespace rtx::scene
