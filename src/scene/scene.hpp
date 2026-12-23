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

// Loaded geometry. It is drawn only through its instances and stays loaded without any.
struct SceneMesh {
    MeshId id;
    std::string name;
    std::shared_ptr<const Mesh> geometry;  // immutable after load
    MeshSource source;                     // where the geometry can be read again
    std::uint64_t fingerprint{0};          // of the geometry
    Aabb bounds;                           // of the geometry, in its own coordinates
};

// One appearance of a mesh in the scene.
struct SceneInstance {
    InstanceId id;
    MeshId mesh;
    std::string name;
    glm::mat4 placement{1.0F};
    // The placement as position, rotation and scale; only close to it when `transformExact` is
    // false (a matrix with skew).
    Transform transform;
    bool transformExact{true};
    bool visible{true};  // false: hidden by the user; the renderer does not know it
};

// Computes bounds and fingerprint.
[[nodiscard]] SceneMesh makeMesh(MeshId id, std::string name, std::shared_ptr<const Mesh> geometry,
                                 MeshSource source);
// An instance at the initial, normalizing placement.
[[nodiscard]] SceneInstance makeInstance(InstanceId id, std::string name, const SceneMesh& mesh);

// Meshes and their instances, both in the order of their ids. Names are unique over both when they
// are added through SceneEditor, which also tells the renderer and records undo. Pointers and spans
// are valid until the next change of the scene.
class Scene {
public:
    // The id must not be in the scene.
    void insert(SceneMesh mesh);
    // The mesh of the instance must be in the scene.
    void insert(SceneInstance instance);
    // Removes a mesh with its instances. Returns false when there is none.
    bool remove(MeshId id);
    bool remove(InstanceId id);
    // Replaces the instance with the same id. Returns false when there is none.
    bool replace(SceneInstance instance);
    bool rename(MeshId id, std::string name);

    [[nodiscard]] const SceneMesh* find(MeshId id) const noexcept;
    [[nodiscard]] const SceneInstance* find(InstanceId id) const noexcept;
    [[nodiscard]] const SceneMesh* findMesh(std::string_view name) const noexcept;  // sameName()
    [[nodiscard]] const SceneInstance* findInstance(std::string_view name) const noexcept;

    [[nodiscard]] std::span<const SceneMesh> meshes() const noexcept { return meshes_; }
    [[nodiscard]] std::span<const SceneInstance> instances() const noexcept { return instances_; }
    [[nodiscard]] std::vector<SceneInstance> instancesOf(MeshId mesh) const;
    [[nodiscard]] bool empty() const noexcept { return meshes_.empty(); }

    // Larger than every id that was ever in the scene.
    [[nodiscard]] std::uint32_t nextId() const noexcept { return nextId_; }

private:
    std::vector<SceneMesh> meshes_;
    std::vector<SceneInstance> instances_;
    std::uint32_t nextId_{1};
};

}  // namespace rtx::scene
