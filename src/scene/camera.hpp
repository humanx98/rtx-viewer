#pragma once

#include <glm/glm.hpp>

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
    [[nodiscard]] glm::mat4 projection(float aspect) const;
};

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
