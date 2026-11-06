#include "scene/scene.hpp"

#include "scene/bounds.hpp"

#include <utility>

namespace rtx::scene {

const SceneObject& Scene::add(std::string name, std::shared_ptr<const Mesh> mesh) {
    const Aabb bounds = computeAabb(*mesh);
    SceneObject object{
        .id = nextId_,
        .name = std::move(name),
        .mesh = std::move(mesh),
        .bounds = bounds,
        .placement = normalizationMatrix(bounds),
    };
    ++nextId_.value;
    objects_.push_back(std::move(object));
    return objects_.back();
}

}  // namespace rtx::scene
