#include "scene/scene.hpp"

#include "scene/bounds.hpp"
#include "scene/names.hpp"

#include <algorithm>
#include <utility>

namespace rtx::scene {

SceneObject Scene::makeObject(std::string name, std::shared_ptr<const Mesh> mesh,
                              MeshSource source) const {
    const Aabb bounds = computeAabb(*mesh);
    const std::uint64_t content = fingerprint(*mesh);
    return SceneObject{
        .id = nextId_,
        .name = std::move(name),
        .mesh = std::move(mesh),
        .source = std::move(source),
        .meshFingerprint = content,
        .bounds = bounds,
        .placement = normalizationMatrix(bounds),
        .transform = {},
        .transformExact = true,
    };
}

const SceneObject& Scene::add(std::string name, std::shared_ptr<const Mesh> mesh,
                              MeshSource source) {
    return insert(makeObject(std::move(name), std::move(mesh), std::move(source)));
}

const SceneObject& Scene::insert(SceneObject object) {
    nextId_.value = std::max(nextId_.value, object.id.value + 1);
    const auto place = std::ranges::upper_bound(objects_, object.id, {}, &SceneObject::id);
    return *objects_.insert(place, std::move(object));
}

std::optional<SceneObject> Scene::remove(ObjectId id) {
    const auto found = std::ranges::find(objects_, id, &SceneObject::id);
    if (found == objects_.end()) {
        return std::nullopt;
    }
    std::optional<SceneObject> removed{std::move(*found)};
    objects_.erase(found);
    return removed;
}

bool Scene::replace(SceneObject object) {
    const auto found = std::ranges::find(objects_, object.id, &SceneObject::id);
    if (found == objects_.end()) {
        return false;
    }
    *found = std::move(object);
    return true;
}

const SceneObject* Scene::find(ObjectId id) const noexcept {
    const auto found = std::ranges::find(objects_, id, &SceneObject::id);
    return found == objects_.end() ? nullptr : &*found;
}

const SceneObject* Scene::find(std::string_view name) const noexcept {
    const auto found = std::ranges::find_if(
        objects_, [&](const SceneObject& object) { return sameName(object.name, name); });
    return found == objects_.end() ? nullptr : &*found;
}

}  // namespace rtx::scene
