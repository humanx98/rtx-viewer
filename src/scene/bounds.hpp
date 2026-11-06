#pragma once

#include "scene/mesh.hpp"

#include <glm/glm.hpp>

namespace rtx::scene {

// Bounding box of the vertices referenced by `mesh.indices` (CPU only).
[[nodiscard]] Aabb computeAabb(const Mesh& mesh);

// Placement matrix that centers the box at the origin and uniformly scales it so that its
// largest extent fits exactly within [-1, 1], preserving proportions. Vertex data is never
// modified (constitution, Principle V).
[[nodiscard]] glm::mat4 normalizationMatrix(const Aabb& bounds);

}  // namespace rtx::scene
