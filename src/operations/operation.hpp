#pragma once

#include "scene/mesh.hpp"
#include "scene/mesh_source.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"
#include "scene/transform.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Everything that can be asked about the scene or changed in it, as plain data. Text commands and
// the language model create these (specs/010-scene-commands/data-model.md). `mesh`, `instance` and
// `object` (either) are references as SceneEditor::resolve() takes them: "lucy", "#3" or "3".
namespace rtx::operations {

using scene::ChangeMode;

// --- Reading ---
struct ListScene {};
struct DescribeObject {
    std::string object;
};
struct DescribeInstance {
    std::string instance;
};
struct ListModels {};

// --- Changing ---
// Loads a model; it appears as the first instance. Changes nothing when it is loaded already.
struct AddMesh {
    std::string model;                // name in the ModelCatalog
    std::optional<std::string> name;  // of the mesh; default: the name of the model
};
// Another instance of a loaded mesh, at the initial placement.
struct AddInstance {
    std::string mesh;
    std::optional<std::string> name;  // of the instance; default: "<mesh>_<number>"
};
// Shows a model once more, whether it is loaded or not: becomes AddInstance or AddMesh. `model` is
// a loaded mesh or a name in the ModelCatalog.
struct AddObject {
    std::string model;
    std::optional<std::string> name;  // of the instance, or of the mesh when it has to be loaded
};
// The mesh stays loaded, also without instances.
struct DeleteInstance {
    std::string instance;
};
// Also deletes all its instances.
struct DeleteMesh {
    std::string mesh;
};
struct RenameObject {
    std::string object;
    std::string name;
};
struct ChangePosition {
    std::string instance;
    glm::vec3 value{0.0F};
    ChangeMode mode{ChangeMode::Set};
};
struct ChangeRotation {
    std::string instance;
    glm::vec3 degrees{0.0F};
    ChangeMode mode{ChangeMode::Set};
};
struct ChangeScale {
    std::string instance;
    glm::vec3 factors{1.0F};
    ChangeMode mode{ChangeMode::Set};
};
struct SetMatrix {
    std::string instance;
    glm::mat4 matrix{1.0F};  // from the mesh's own coordinates to the scene
};
struct Undo {};

using Operation = std::variant<ListScene, DescribeObject, DescribeInstance, ListModels, AddMesh,
                               AddInstance, AddObject, DeleteInstance, DeleteMesh, RenameObject,
                               ChangePosition, ChangeRotation, ChangeScale, SetMatrix, Undo>;

// --- Results ---
struct MeshSummary {
    scene::MeshId id;
    std::string name;
    std::size_t triangles{0};
};
struct InstanceSummary {
    scene::InstanceId id;
    std::string name;
    scene::Transform transform;
    bool transformExact{true};  // false: skew, rotation and scale are approximate
};

struct SceneList {
    struct Entry {
        MeshSummary mesh;
        std::vector<InstanceSummary> instances;  // by id
    };
    std::vector<Entry> meshes;  // by id
};
struct MeshDescription {
    MeshSummary summary;
    std::size_t vertices{0};
    scene::MeshSource source;
    scene::Aabb bounds;  // in the mesh's own coordinates
    std::vector<InstanceSummary> instances;
};
struct InstanceDescription {
    InstanceSummary summary;
    MeshSummary mesh;
    std::size_t vertices{0};
    glm::mat4 matrix{1.0F};
    scene::Aabb bounds;  // in the scene, of the transformed vertices
};
struct ModelList {
    std::vector<scene::ModelEntry> models;
    std::filesystem::path folder;  // where the user puts models
};
struct MeshAdded {
    MeshSummary mesh;
    InstanceSummary instance;
    std::vector<InstanceSummary> samePlace;  // other instances at the same position
};
struct MeshAlreadyLoaded {
    MeshSummary mesh;
};
struct InstanceAdded {
    InstanceSummary instance;
    std::vector<InstanceSummary> samePlace;
};
struct InstanceDeleted {
    InstanceSummary instance;
    MeshSummary mesh;
    std::size_t instancesLeft{0};  // of the mesh
};
struct MeshDeleted {
    MeshSummary mesh;
    std::size_t instances{0};  // deleted with it
};
struct ObjectRenamed {
    scene::ObjectId id;
    std::string name;
    std::string oldName;
};
enum class PlacementPart : std::uint8_t { Position, Rotation, Scale, Matrix };
struct InstancePlaced {
    InstanceSummary instance;
    PlacementPart part{PlacementPart::Position};
    bool skewRemoved{false};
};
struct ChangeUndone {
    std::string what;        // several changes: separated by commas, the newest first
    std::size_t changes{1};  // more than one for a batch
    std::size_t stepsLeft{0};
    // Set when a deleted mesh came back with new content because its source has changed.
    std::optional<scene::MeshSource> changedSource;
};

using Outcome = std::variant<SceneList, MeshDescription, InstanceDescription, ModelList, MeshAdded,
                             MeshAlreadyLoaded, InstanceAdded, InstanceDeleted, MeshDeleted,
                             ObjectRenamed, InstancePlaced, ChangeUndone>;

}  // namespace rtx::operations
