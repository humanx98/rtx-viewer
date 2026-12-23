#pragma once

#include "scene/mesh.hpp"
#include "scene/mesh_source.hpp"
#include "scene/transform.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::scene {

struct SceneObject {
    ObjectId id;
    std::string name;                  // unique in the scene when added through SceneEditor
    std::shared_ptr<const Mesh> mesh;  // immutable after load
    MeshSource source;                 // where the mesh can be read again
    std::uint64_t meshFingerprint{0};  // of the mesh, like the bounds computed once at load
    Aabb bounds;                       // of the mesh
    glm::mat4 placement{1.0F};         // initialized to normalizationMatrix(bounds)
    // The placement as position, rotation and scale; only close to it when `transformExact` is
    // false (a matrix with skew).
    Transform transform;
    bool transformExact{true};
};

// In-memory list of objects, in the order of their ids. Changes of the running viewer go through
// SceneEditor, which also tells the renderer and records undo.
class Scene {
public:
    // A new object with the next id, bounds and the normalizing placement; not in the scene yet.
    [[nodiscard]] SceneObject makeObject(std::string name, std::shared_ptr<const Mesh> mesh,
                                         MeshSource source) const;

    // Adds makeObject(). Ids are unique, monotonically increasing and never given to another
    // object. The returned reference is valid until the next change of the scene.
    const SceneObject& add(std::string name, std::shared_ptr<const Mesh> mesh, MeshSource source);
    // Adds an object with its own id, which must not be in the scene.
    const SceneObject& insert(SceneObject object);
    // The removed object; nothing when the id is not in the scene.
    std::optional<SceneObject> remove(ObjectId id);
    // Replaces the object with the same id. Returns false when there is none.
    bool replace(SceneObject object);

    [[nodiscard]] const SceneObject* find(ObjectId id) const noexcept;
    [[nodiscard]] const SceneObject* find(std::string_view name) const noexcept;  // sameName()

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
