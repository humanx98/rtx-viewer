#pragma once

#include "operations/settings.hpp"
#include "render/render_stats.hpp"
#include "scene/camera.hpp"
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

// Everything that can be asked about scene, camera and settings or changed in them, as plain data.
// Text commands and the language models create these (specs/010-scene-commands/data-model.md and
// specs/013-viewer-control/data-model.md). `mesh`, `instance` and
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
struct DescribeSettings {};
struct DescribeCamera {};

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
// Removes all meshes and instances. Camera and settings stay.
struct ClearScene {};
// Takes an instance out of the picture, or brings it back. It keeps its place and its mesh.
struct SetVisible {
    std::string instance;
    bool visible{true};
};
// The value as text, see findChoice().
struct ChangeSetting {
    Setting setting{Setting::Pause};
    std::string value;
};
// The camera at this point; it looks at the same target.
struct PlaceCamera {
    glm::vec3 position{0.0F};
};
struct LookAt {
    glm::vec3 point{0.0F};
};
// The camera goes around its target, to its right and up. Degrees.
struct Orbit {
    float right{0.0F};
    float up{0.0F};
};
struct ChangeDistance {
    static constexpr float kDefaultFactor = 1.5F;
    bool closer{true};
    float factor{kDefaultFactor};  // at least 1
};
struct ViewFrom {
    scene::FixedView view{scene::FixedView::Front};
};
// Shows all of a mesh (its visible instances) or of an instance, from the same direction.
struct FrameObject {
    std::string object;
};
struct ResetCamera {};
struct Undo {
    // Only when this is the newest change, see SceneOperations::newestChange().
    std::optional<std::uint64_t> only = std::nullopt;
};

// --- Files ---
// A new PNG of the Viewport in the folder for snapshots; nothing that undo takes back.
struct SaveSnapshot {
    std::optional<std::string> name;  // default: date and time
};

using Operation =
    std::variant<ListScene, DescribeObject, DescribeInstance, ListModels, DescribeSettings,
                 DescribeCamera, AddMesh, AddInstance, AddObject, DeleteInstance, DeleteMesh,
                 RenameObject, ChangePosition, ChangeRotation, ChangeScale, SetMatrix, ClearScene,
                 SetVisible, ChangeSetting, PlaceCamera, LookAt, Orbit, ChangeDistance, ViewFrom,
                 FrameObject, ResetCamera, Undo, SaveSnapshot>;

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
    bool visible{true};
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
struct SettingsDescription {
    std::vector<SettingInfo> settings;
    render::StatsSnapshot stats;
};
struct CameraDescription {
    glm::vec3 position{0.0F};
    glm::vec3 target{0.0F};
    float distance{0.0F};
    float yaw{0.0F};    // degrees; 0: from the front, 90: from the right
    float pitch{0.0F};  // degrees above the target
};
struct SceneCleared {
    std::size_t meshes{0};
    std::size_t instances{0};
};
struct VisibilitySet {
    InstanceSummary instance;
    bool changed{true};  // false: it was so already
};
struct SettingChanged {
    SettingInfo setting;  // as it is now
    std::string before;
    bool changed{true};  // false: it was set already
    // Others that are different now because of it.
    std::vector<SettingInfo> consequences;
};
struct CameraMoved {
    CameraDescription camera;
    bool changed{true};
    bool pitchLimited{false};
    bool targetMoved{false};  // the camera was put at its target
    // Framing an instance that is hidden.
    std::optional<std::string> hidden;
};
struct SnapshotSaved {
    std::filesystem::path path;
    std::uint32_t width{0};
    std::uint32_t height{0};
};
struct ChangeUndone {
    std::string what;        // several changes: separated by commas, the newest first
    std::size_t changes{1};  // more than one for a batch
    // Settings that could not be brought back, with the reason. They are left as they are.
    std::vector<std::string> problems;
    std::size_t stepsLeft{0};
    // Set when a deleted mesh came back with new content because its source has changed.
    std::optional<scene::MeshSource> changedSource;
};

using Outcome =
    std::variant<SceneList, MeshDescription, InstanceDescription, ModelList, SettingsDescription,
                 CameraDescription, MeshAdded, MeshAlreadyLoaded, InstanceAdded, InstanceDeleted,
                 MeshDeleted, ObjectRenamed, InstancePlaced, SceneCleared, VisibilitySet,
                 SettingChanged, CameraMoved, ChangeUndone, SnapshotSaved>;

// Nothing is changed by it, whatever its result is.
[[nodiscard]] bool onlyReads(const Operation& operation) noexcept;
// Something that undo can take back.
[[nodiscard]] bool isChange(const Outcome& outcome) noexcept;

}  // namespace rtx::operations
