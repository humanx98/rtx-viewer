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
#include <variant>
#include <vector>

// Everything that can be asked about the scene or changed in it, as plain data. Text commands
// create these today, a language model will later (specs/010-scene-commands/data-model.md).
// `object` is a reference as SceneEditor::resolve() takes it: "lucy", "#3" or "3".
namespace rtx::operations {

using scene::ChangeMode;

// --- Reading ---
struct ListObjects {};
struct DescribeObject {
    std::string object;
};
struct ListModels {};

// --- Changing ---
struct AddModel {
    std::string model;                // name in the ModelCatalog
    std::optional<std::string> name;  // of the new object; default: the name of the model
};
struct DuplicateObject {
    std::string object;
    std::optional<std::string> name;
};
struct DeleteObject {
    std::string object;
};
struct RenameObject {
    std::string object;
    std::string name;
};
struct ChangePosition {
    std::string object;
    glm::vec3 value{0.0F};
    ChangeMode mode{ChangeMode::Set};
};
struct ChangeRotation {
    std::string object;
    glm::vec3 degrees{0.0F};
    ChangeMode mode{ChangeMode::Set};
};
struct ChangeScale {
    std::string object;
    glm::vec3 factors{1.0F};
    ChangeMode mode{ChangeMode::Set};
};
struct SetMatrix {
    std::string object;
    glm::mat4 matrix{1.0F};  // from the mesh's own coordinates to the scene
};
struct Undo {};

using Operation =
    std::variant<ListObjects, DescribeObject, ListModels, AddModel, DuplicateObject, DeleteObject,
                 RenameObject, ChangePosition, ChangeRotation, ChangeScale, SetMatrix, Undo>;

// --- Results ---
struct ObjectSummary {
    scene::ObjectId id;
    std::string name;
    scene::Transform transform;
    bool transformExact{true};  // false: skew, rotation and scale are approximate
    std::size_t triangles{0};
};

struct ObjectList {
    std::vector<ObjectSummary> objects;  // by id
};
struct ObjectDescription {
    ObjectSummary summary;
    std::size_t vertices{0};
    glm::mat4 matrix{1.0F};
    scene::Aabb sceneBounds;  // of the transformed vertices
    scene::Aabb meshBounds;   // in the mesh's own coordinates
};
struct ModelList {
    std::vector<scene::ModelEntry> models;
    std::filesystem::path folder;  // where the user puts models
};
struct ObjectAdded {
    ObjectSummary object;
    std::optional<ObjectSummary> original;  // of a duplicate
};
struct ObjectDeleted {
    ObjectSummary object;
};
struct ObjectRenamed {
    ObjectSummary object;
    std::string oldName;
};
enum class PlacementPart : std::uint8_t { Position, Rotation, Scale, Matrix };
struct ObjectPlaced {
    ObjectSummary object;
    PlacementPart part{PlacementPart::Position};
    bool skewRemoved{false};
};
struct ChangeUndone {
    std::string what;
    std::size_t stepsLeft{0};
    // Set when a deleted object came back with new content because its source has changed.
    std::optional<scene::MeshSource> changedSource;
};

using Outcome = std::variant<ObjectList, ObjectDescription, ModelList, ObjectAdded, ObjectDeleted,
                             ObjectRenamed, ObjectPlaced, ChangeUndone>;

}  // namespace rtx::operations
