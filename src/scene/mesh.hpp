#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <compare>
#include <cstdint>
#include <vector>

namespace rtx::scene {

// Triangle mesh as loaded from a file.
struct Mesh {
    // Copied verbatim from the OBJ; never modified (normalization only changes the placement).
    std::vector<glm::vec3> positions;
    // Triangle list; size() % 3 == 0; every index < positions.size().
    std::vector<std::uint32_t> indices;

    [[nodiscard]] std::size_t triangleCount() const noexcept { return indices.size() / 3; }
};

// Axis-aligned bounding box.
struct Aabb {
    glm::vec3 min{0.0F};
    glm::vec3 max{0.0F};

    [[nodiscard]] glm::vec3 center() const noexcept { return (min + max) * 0.5F; }
    [[nodiscard]] glm::vec3 extent() const noexcept { return max - min; }
    [[nodiscard]] float largestExtent() const noexcept {
        const glm::vec3 e = extent();
        return std::max({e.x, e.y, e.z});
    }
};

// Identifiers of the meshes and instances of a scene. Both are numbered together: unique within the
// session, monotonically increasing, never reused.
struct MeshId {
    std::uint32_t value{0};

    [[nodiscard]] constexpr auto operator<=>(const MeshId&) const noexcept = default;
};
struct InstanceId {
    std::uint32_t value{0};

    [[nodiscard]] constexpr auto operator<=>(const InstanceId&) const noexcept = default;
};

}  // namespace rtx::scene
