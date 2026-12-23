#include "scene/scene.hpp"

#include "scene/bounds.hpp"
#include "scene/names.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace rtx::scene {

namespace {

// Null when there is none.
template <class T, class Id>
[[nodiscard]] auto* findById(T& items, Id id) noexcept {
    const auto found = std::ranges::find(items, id, [](const auto& item) { return item.id; });
    return found == items.end() ? nullptr : &*found;
}

template <class T>
[[nodiscard]] const T* findByName(const std::vector<T>& items, std::string_view name) noexcept {
    const auto found =
        std::ranges::find_if(items, [&](const T& item) { return sameName(item.name, name); });
    return found == items.end() ? nullptr : &*found;
}

template <class T>
void insertById(std::vector<T>& items, T item) {
    const auto place = std::ranges::upper_bound(items, item.id, {}, &T::id);
    items.insert(place, std::move(item));
}

}  // namespace

SceneMesh makeMesh(MeshId id, std::string name, std::shared_ptr<const Mesh> geometry,
                   MeshSource source) {
    const Aabb bounds = computeAabb(*geometry);
    const std::uint64_t content = fingerprint(*geometry);
    return {.id = id,
            .name = std::move(name),
            .geometry = std::move(geometry),
            .source = std::move(source),
            .fingerprint = content,
            .bounds = bounds};
}

SceneInstance makeInstance(InstanceId id, std::string name, const SceneMesh& mesh) {
    return {.id = id,
            .mesh = mesh.id,
            .name = std::move(name),
            .placement = normalizationMatrix(mesh.bounds),
            .transform = {},
            .transformExact = true};
}

void Scene::insert(SceneMesh mesh) {
    nextId_ = std::max(nextId_, mesh.id.value + 1);
    insertById(meshes_, std::move(mesh));
}

void Scene::insert(SceneInstance instance) {
    nextId_ = std::max(nextId_, instance.id.value + 1);
    insertById(instances_, std::move(instance));
}

bool Scene::remove(MeshId id) {
    std::erase_if(instances_, [&](const SceneInstance& instance) { return instance.mesh == id; });
    return std::erase_if(meshes_, [&](const SceneMesh& mesh) { return mesh.id == id; }) > 0;
}

bool Scene::remove(InstanceId id) {
    return std::erase_if(instances_,
                         [&](const SceneInstance& instance) { return instance.id == id; }) > 0;
}

bool Scene::replace(SceneInstance instance) {
    SceneInstance* const found = findById(instances_, instance.id);
    if (found == nullptr) {
        return false;
    }
    *found = std::move(instance);
    return true;
}

bool Scene::rename(MeshId id, std::string name) {
    SceneMesh* const found = findById(meshes_, id);
    if (found == nullptr) {
        return false;
    }
    found->name = std::move(name);
    return true;
}

const SceneMesh* Scene::find(MeshId id) const noexcept {
    return findById(meshes_, id);
}

const SceneInstance* Scene::find(InstanceId id) const noexcept {
    return findById(instances_, id);
}

const SceneMesh* Scene::findMesh(std::string_view name) const noexcept {
    return findByName(meshes_, name);
}

const SceneInstance* Scene::findInstance(std::string_view name) const noexcept {
    return findByName(instances_, name);
}

std::vector<SceneInstance> Scene::instancesOf(MeshId mesh) const {
    std::vector<SceneInstance> result;
    std::ranges::copy_if(instances_, std::back_inserter(result),
                         [&](const SceneInstance& instance) { return instance.mesh == mesh; });
    return result;
}

}  // namespace rtx::scene
