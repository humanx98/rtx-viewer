#pragma once

#include "scene/mesh.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace rtx::scene {

struct SceneObject {
    ObjectId id;
    std::string name;                       // source file name (no directory)
    std::shared_ptr<const Mesh> mesh;       // immutable after load
    Aabb bounds;                            // computed once on the CPU at load
    glm::mat4 placement{1.0F};              // initialized to normalizationMatrix(bounds)
};

// In-memory list of objects. Starts empty; grows by one object per successfully opened file.
class Scene {
public:
    // Computes bounds and the normalizing placement; ids are unique, monotonically increasing
    // and never reused. The returned reference is valid until the next call to add().
    const SceneObject& add(std::string name, std::shared_ptr<const Mesh> mesh);

    // The id the next add() will assign.
    [[nodiscard]] ObjectId nextId() const noexcept { return nextId_; }

    [[nodiscard]] std::span<const SceneObject> objects() const noexcept { return objects_; }
    [[nodiscard]] std::size_t size() const noexcept { return objects_.size(); }
    [[nodiscard]] bool empty() const noexcept { return objects_.empty(); }

private:
    std::vector<SceneObject> objects_;
    ObjectId nextId_{1};
};

}  // namespace rtx::scene
