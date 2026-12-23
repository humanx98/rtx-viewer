#pragma once

#include "scene/mesh.hpp"

#include <glm/glm.hpp>

namespace rtx::scene {

// Placement of an object as the user sees it (specs/010-scene-commands/research.md, R3):
//   placement matrix = T(position) * R(rotation) * S(scale) * normalizationMatrix(mesh bounds)
// `position` is where the centre of the mesh's bounding box is in the scene; rotation and scale act
// around it; scale 1 is the size after loading.
struct Transform {
    glm::vec3 position{0.0F};
    glm::vec3 rotation{0.0F};  // degrees around the fixed axes, applied in the order X, Y, Z
    glm::vec3 scale{1.0F};

    [[nodiscard]] bool operator==(const Transform&) const noexcept = default;
};

[[nodiscard]] glm::dmat3 rotationMatrix(const glm::vec3& degrees);

// The angles of a rotation matrix; of the possible triples the one with the smallest sum. Angles
// within `snap` degrees of a whole number are rounded to it.
[[nodiscard]] glm::vec3 rotationAngles(const glm::dmat3& rotation, double snap);

[[nodiscard]] glm::mat4 placementMatrix(const Transform& transform, const Aabb& meshBounds);

struct SplitPlacement {
    Transform transform;
    // False when the matrix has skew: rotation and scale are then only the closest description.
    bool exact{true};
};
// The placement must be affine and must not flatten the object.
[[nodiscard]] SplitPlacement splitPlacement(const glm::mat4& placement, const Aabb& meshBounds);

// `placement` with its rotation / scale part multiplied from the left (scene axes) or from the
// right (object axes); the centre of the object stays where it is. Keeps skew.
[[nodiscard]] glm::mat4 rotatedPlacement(const glm::mat4& placement, const glm::vec3& degrees,
                                         const Aabb& meshBounds);
[[nodiscard]] glm::mat4 scaledPlacement(const glm::mat4& placement, const glm::vec3& factors,
                                        const Aabb& meshBounds);

// Bounding box of the transformed vertices (exact, unlike a transformed box). Reads all indices.
[[nodiscard]] Aabb transformedBounds(const Mesh& mesh, const glm::mat4& placement);

}  // namespace rtx::scene
