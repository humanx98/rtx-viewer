#pragma once

#include "core/error.hpp"
#include "scene/mesh_source.hpp"
#include "scene/scene.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace rtx::scene {

// What draws the scene and has to follow every change. A failed call must leave it unchanged.
class SceneMirror {
public:
    SceneMirror() = default;
    SceneMirror(const SceneMirror&) = delete;
    SceneMirror& operator=(const SceneMirror&) = delete;
    SceneMirror(SceneMirror&&) = delete;
    SceneMirror& operator=(SceneMirror&&) = delete;
    virtual ~SceneMirror() = default;

    [[nodiscard]] virtual std::expected<void, core::Error> addObject(const SceneObject& object) = 0;
    [[nodiscard]] virtual std::expected<void, core::Error> removeObject(ObjectId id) = 0;
    [[nodiscard]] virtual std::expected<void, core::Error>
    setPlacement(ObjectId id, const glm::mat4& placement) = 0;
};

enum class ChangeMode : std::uint8_t {
    Set,     // the value replaces the present one
    Change,  // the value is applied on top of the present one
};

enum class Undoable : bool { No, Yes };

struct PlacedObject {
    SceneObject object;
    bool skewRemoved{false};  // setting rotation or scale of a matrix with skew
};

struct UndoneChange {
    std::string what;  // "delete lucy (#1)"
    std::size_t stepsLeft{0};
    // Set when the mesh of a deleted object was read again and is no longer what it was.
    std::optional<MeshSource> changedSource;
};

// All changes of the scene: checks them, passes them to the mirror, records undo. A change that
// fails leaves scene, mirror and history as they were. The history has no meshes: one that no
// object uses any more is released. See specs/010-scene-commands.
class SceneEditor {
public:
    static constexpr std::size_t kUndoDepth = 100;
    static constexpr float kLargestPosition = 1.0e6F;
    static constexpr float kSmallestScale = 1.0e-4F;
    static constexpr float kLargestScale = 1.0e4F;

    // Both must outlive the editor.
    SceneEditor(Scene& scene, SceneMirror& mirror) : scene_(&scene), mirror_(&mirror) {}

    [[nodiscard]] const Scene& scene() const noexcept { return *scene_; }

    // The object named by `reference`: "#3", a name, or "3". The error names the objects.
    [[nodiscard]] std::expected<ObjectId, core::Error> resolve(std::string_view reference) const;

    // Whether `name` can be given to a new object, or to `renamed`. Returns the trimmed name.
    [[nodiscard]] std::expected<std::string, core::Error>
    availableName(std::string_view name, std::optional<ObjectId> renamed = std::nullopt) const;

    // Adds a mesh; `name` gets a number when it is taken.
    std::expected<SceneObject, core::Error> add(const std::string& name,
                                                std::shared_ptr<const Mesh> mesh, MeshSource source,
                                                Undoable undoable = Undoable::Yes);
    // Copies an object, at the same place. Without a name: that of the original with a number.
    std::expected<SceneObject, core::Error>
    duplicate(ObjectId id, const std::optional<std::string>& name = std::nullopt);
    std::expected<SceneObject, core::Error> remove(ObjectId id);
    std::expected<SceneObject, core::Error> rename(ObjectId id, std::string_view name);

    // Change adds the value.
    std::expected<PlacedObject, core::Error> changePosition(ObjectId id, const glm::vec3& value,
                                                            ChangeMode mode);
    // Change rotates further around the scene axes. Degrees, see Transform.
    std::expected<PlacedObject, core::Error> changeRotation(ObjectId id, const glm::vec3& degrees,
                                                            ChangeMode mode);
    // Change multiplies, along the axes of the object.
    std::expected<PlacedObject, core::Error> changeScale(ObjectId id, const glm::vec3& factors,
                                                         ChangeMode mode);
    std::expected<PlacedObject, core::Error> setMatrix(ObjectId id, const glm::mat4& matrix);

    // What has to be loaded and passed to undo(): the mesh of a deleted object that no other object
    // uses. Nothing when undo() can run at once.
    [[nodiscard]] std::optional<MeshSource> meshToUndo() const;
    std::expected<UndoneChange, core::Error> undo(std::shared_ptr<const Mesh> mesh = nullptr);
    [[nodiscard]] std::size_t undoSteps() const noexcept { return history_.size(); }

private:
    struct Added {
        ObjectId id;
    };
    // An object without its mesh.
    struct State {
        ObjectId id;
        std::string name;
        glm::mat4 placement{1.0F};
        Transform transform;
        bool transformExact{true};
    };
    struct Removed {
        State state;
        MeshSource source;
        std::uint64_t meshFingerprint{0};
        Aabb bounds;
    };
    struct Changed {
        State before;
    };
    struct UndoStep {
        std::string what;
        std::variant<Added, Removed, Changed> change;
    };

    [[nodiscard]] static State stateOf(const SceneObject& object);
    static void restore(SceneObject& object, const State& state);
    // The mesh of an object in the scene with this source and content; null when there is none.
    [[nodiscard]] std::shared_ptr<const Mesh> meshInUse(const MeshSource& source,
                                                        std::uint64_t meshFingerprint) const;
    [[nodiscard]] std::expected<SceneObject, core::Error> object(ObjectId id) const;
    std::expected<SceneObject, core::Error> insert(SceneObject object);
    // Checks the placement of `after`, applies it and records the step.
    std::expected<PlacedObject, core::Error> place(const SceneObject& before, SceneObject after,
                                                   std::string_view what);
    std::expected<PlacedObject, core::Error>
    placeTransform(const SceneObject& before, const Transform& transform, std::string_view what);
    std::expected<PlacedObject, core::Error>
    placeMatrix(const SceneObject& before, const glm::mat4& matrix, std::string_view what);
    std::expected<void, core::Error> revert(const Added& added);
    std::expected<void, core::Error> revert(const Changed& changed);
    // Returns whether the mesh has another content than before.
    std::expected<bool, core::Error> revert(const Removed& removed,
                                            std::shared_ptr<const Mesh> mesh);
    void record(UndoStep step);

    Scene* scene_;
    SceneMirror* mirror_;
    std::deque<UndoStep> history_;  // newest last
};

// "lucy (#1)"
[[nodiscard]] std::string label(const SceneObject& object);

}  // namespace rtx::scene
