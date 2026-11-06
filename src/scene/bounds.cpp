#include "scene/bounds.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <limits>

namespace rtx::scene {

Aabb computeAabb(const Mesh& mesh) {
    if (mesh.indices.empty()) {
        return Aabb{};
    }

    constexpr float kInf = std::numeric_limits<float>::infinity();
    Aabb box{.min = glm::vec3{kInf}, .max = glm::vec3{-kInf}};
    for (const std::uint32_t index : mesh.indices) {
        const glm::vec3& p = mesh.positions[index];
        box.min = glm::min(box.min, p);
        box.max = glm::max(box.max, p);
    }
    return box;
}

glm::mat4 normalizationMatrix(const Aabb& bounds) {
    const float largest = bounds.largestExtent();
    const float scale = largest > 0.0F ? 2.0F / largest : 1.0F;
    return glm::scale(glm::mat4{1.0F}, glm::vec3{scale}) *
           glm::translate(glm::mat4{1.0F}, -bounds.center());
}

}  // namespace rtx::scene
