#pragma once

#include "core/error.hpp"
#include "scene/mesh_source.hpp"
#include "scene/scene.hpp"

#include <glm/glm.hpp>

#include <any>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::scene {

// A mesh or an instance.
using ObjectId = std::variant<MeshId, InstanceId>;

// What draws the scene and has to follow every change. A failed call must leave it unchanged. It is
// told about visible instances only.
class SceneMirror {
public:
    SceneMirror() = default;
    SceneMirror(const SceneMirror&) = delete;
    SceneMirror& operator=(const SceneMirror&) = delete;
    SceneMirror(SceneMirror&&) = delete;
    SceneMirror& operator=(SceneMirror&&) = delete;
    virtual ~SceneMirror() = default;

    using Status = std::expected<void, core::Error>;
    [[nodiscard]] virtual Status addMesh(const SceneMesh& mesh) = 0;
    [[nodiscard]] virtual Status removeMesh(MeshId id) = 0;  // with its instances
    [[nodiscard]] virtual Status addInstances(std::span<const SceneInstance> instances) = 0;
    // These in place of all present ones; may be empty.
    [[nodiscard]] virtual Status setInstances(std::span<const SceneInstance> instances) = 0;
    [[nodiscard]] virtual Status removeInstance(InstanceId id) = 0;
    [[nodiscard]] virtual Status setPlacement(InstanceId id, const glm::mat4& placement) = 0;
};

enum class ChangeMode : std::uint8_t {
    Set,     // the value replaces the present one
    Change,  // the value is applied on top of the present one
};

enum class Undoable : bool { No, Yes };

// Changes with the same group are taken back together, as far as no other change is between them.
using UndoGroup = std::uint64_t;

struct AddedMesh {
    SceneMesh mesh;
    SceneInstance instance;  // the first one
};

struct RemovedMesh {
    SceneMesh mesh;
    std::size_t instances{0};  // removed with it
};

struct ClearedScene {
    std::size_t meshes{0};
    std::size_t instances{0};
};

struct PlacedInstance {
    SceneInstance instance;
    bool skewRemoved{false};  // setting rotation or scale of a matrix with skew
};

struct UndoneChange {
    std::string what;  // "delete instance lucy_1 (#2)"
    // Changes with the same number are one for the user and have the same `what`; 0: a change of
    // its own.
    std::uint64_t whole{0};
    std::size_t stepsLeft{0};
    // Set when a deleted mesh was read again and is no longer what it was.
    std::optional<MeshSource> changedSource;
    bool groupContinues{false};  // the next step belongs to the same group
};

// All changes of the scene: checks them, passes them to the mirror, records undo. A change that
// fails leaves scene, mirror and history as they were. The history has no meshes: one that no
// object uses any more is released. See specs/010-scene-commands. It can also hold changes outside
// the scene, so that everything the user can take back is in one order (specs/013-viewer-control).
class SceneEditor {
public:
    static constexpr std::size_t kUndoDepth = 100;  // steps, see undoSteps()
    static constexpr float kLargestPosition = 1.0e6F;
    static constexpr float kSmallestScale = 1.0e-4F;
    static constexpr float kLargestScale = 1.0e4F;

    // Both must outlive the editor.
    SceneEditor(Scene& scene, SceneMirror& mirror) : scene_(&scene), mirror_(&mirror) {}

    [[nodiscard]] const Scene& scene() const noexcept { return *scene_; }

    // What `reference` names: "#3", a name, or "3". The errors name what is possible; also when a
    // mesh is given for an instance or the other way round.
    [[nodiscard]] std::expected<ObjectId, core::Error> resolve(std::string_view reference) const;
    [[nodiscard]] std::expected<MeshId, core::Error> resolveMesh(std::string_view reference) const;
    [[nodiscard]] std::expected<InstanceId, core::Error>
    resolveInstance(std::string_view reference) const;

    // Whether `name` can be given to something new, or to `renamed`. Returns the trimmed name.
    [[nodiscard]] std::expected<std::string, core::Error>
    availableName(std::string_view name, std::optional<ObjectId> renamed = std::nullopt) const;

    // The mesh that was loaded from `source`; null when there is none.
    [[nodiscard]] const SceneMesh* findMesh(const MeshSource& source) const;
    // Instances whose position is that of `instance`, without itself.
    [[nodiscard]] std::vector<SceneInstance> samePlace(const SceneInstance& instance) const;

    // Adds a mesh with its first instance; `name` gets a number when it is taken.
    std::expected<AddedMesh, core::Error> addMesh(const std::string& name,
                                                  std::shared_ptr<const Mesh> geometry,
                                                  MeshSource source,
                                                  Undoable undoable = Undoable::Yes);
    // Adds an instance at the initial placement. Without a name: "<mesh>_<lowest free number>".
    std::expected<SceneInstance, core::Error>
    addInstance(MeshId mesh, const std::optional<std::string>& name = std::nullopt,
                Undoable undoable = Undoable::Yes);
    // Removes a mesh with all its instances.
    std::expected<RemovedMesh, core::Error> remove(MeshId id);
    // The mesh stays, also without instances.
    std::expected<SceneInstance, core::Error> remove(InstanceId id);
    // Removes everything. One change for the user.
    std::expected<ClearedScene, core::Error> clear();
    // Takes an instance out of the picture or brings it back. Nothing is recorded when it is so
    // already.
    std::expected<SceneInstance, core::Error> setVisible(InstanceId id, bool visible);
    // Returns the new name.
    std::expected<std::string, core::Error> rename(ObjectId id, std::string_view name);

    // Change adds the value.
    std::expected<PlacedInstance, core::Error> changePosition(InstanceId id, const glm::vec3& value,
                                                              ChangeMode mode);
    // Change rotates further around the scene axes. Degrees, see Transform.
    std::expected<PlacedInstance, core::Error>
    changeRotation(InstanceId id, const glm::vec3& degrees, ChangeMode mode);
    // Change multiplies, along the axes of the object.
    std::expected<PlacedInstance, core::Error> changeScale(InstanceId id, const glm::vec3& factors,
                                                           ChangeMode mode);
    std::expected<PlacedInstance, core::Error> setMatrix(InstanceId id, const glm::mat4& matrix);

    // What has to be loaded and passed to undo(): the geometry of a deleted mesh. Nothing when
    // undo() can run at once.
    [[nodiscard]] std::optional<MeshSource> meshToUndo() const;
    std::expected<UndoneChange, core::Error> undo(std::shared_ptr<const Mesh> geometry = nullptr);

    // Records a change of something else. The editor only keeps `before`: the caller brings it
    // back when outsideToUndo() gives it, and calls undo() to drop the step.
    enum class Belongs : std::uint8_t {
        ToGroup,  // to the group that is being recorded, if any
        Alone,
    };
    // Returns the number of the step.
    std::uint64_t recordOutside(std::string what, std::any before,
                                Belongs belongs = Belongs::ToGroup);
    // Null when the newest change is one of the scene, or there is none.
    [[nodiscard]] const std::any* outsideToUndo() const noexcept;
    [[nodiscard]] bool isNewest(std::uint64_t step) const noexcept {
        return !history_.empty() && history_.back().number == step;
    }
    // The number of the newest step; 0: there is nothing to undo.
    [[nodiscard]] std::uint64_t newestStep() const noexcept {
        return history_.empty() ? 0 : history_.back().number;
    }
    // The same, when undoing the last step takes back everything that was recorded in `group`;
    // otherwise 0.
    [[nodiscard]] std::uint64_t newestStepOf(UndoGroup group) const noexcept;
    // What the user can take back: a group counts as one.
    [[nodiscard]] std::size_t undoSteps() const noexcept;
    // Whether undoing the last step takes back more than one change.
    [[nodiscard]] bool undoesSeveral() const noexcept;

    // The changes between these two calls belong together. undo() still takes back one change and
    // tells whether the group goes on.
    void beginGroup() noexcept { beginGroup(newGroup()); }
    // The same group can be begun again later. With `whole` its changes are one for the user, with
    // this description.
    void beginGroup(UndoGroup group, std::string whole = {}) noexcept {
        group_ = group;
        whole_ = newWhole(std::move(whole));
    }
    [[nodiscard]] UndoGroup newGroup() noexcept { return ++lastGroup_; }
    void endGroup() noexcept {
        group_ = kNoGroup;
        whole_ = {};
    }

    // Changes that take effect together or not at all. Between these calls the scene changes, but
    // the mirror is told nothing; commit() then passes on only the difference. undo() can be used
    // too, except for a deleted mesh. See specs/014-operation-lists/research.md.
    void beginTogether();
    [[nodiscard]] bool together() const noexcept { return together_.has_value(); }
    // When the mirror fails, everything is as it was at the beginning. With `kind`, such as "list",
    // the changes are one for the user.
    std::expected<void, core::Error> commit(std::string_view kind = {});
    void rollBack();

private:
    static constexpr UndoGroup kNoGroup = 0;

    struct MeshAdded {
        MeshId id;
    };
    struct InstanceAdded {
        InstanceId id;
    };
    struct MeshRemoved {
        SceneMesh mesh;  // without its geometry
        std::vector<SceneInstance> instances;
    };
    struct InstanceRemoved {
        SceneInstance instance;
    };
    struct InstanceChanged {
        SceneInstance before;
    };
    struct MeshRenamed {
        MeshId id;
        std::string before;
    };
    struct Outside {
        std::any before;
    };
    struct UndoStep {
        std::string what;
        std::variant<MeshAdded, InstanceAdded, MeshRemoved, InstanceRemoved, InstanceChanged,
                     MeshRenamed, Outside>
            change;
        UndoGroup group{kNoGroup};
        std::uint64_t whole{0};
        std::uint64_t number{0};
    };
    // A description that several changes share.
    struct Whole {
        std::string what;
        std::uint64_t number{0};
    };
    struct Together {
        Scene before;
        SceneMirror* mirror;
        std::size_t kept{0};           // steps of the history from before that are still there
        std::vector<UndoStep> undone;  // the others, the newest first
    };
    using Status = SceneMirror::Status;

    [[nodiscard]] Whole newWhole(std::string what) noexcept {
        const std::uint64_t number = what.empty() ? 0 : ++lastWhole_;
        return {.what = std::move(what), .number = number};
    }
    // Tells the mirror what is different from `before`, or nothing when it fails.
    Status passOn(const Scene& before);
    void shortenHistory();
    [[nodiscard]] std::optional<ObjectId> lookUp(std::string_view reference) const;
    [[nodiscard]] bool nameTaken(std::string_view name) const;
    // For an instance that got no name.
    [[nodiscard]] std::string freeInstanceName(std::string_view mesh) const;
    [[nodiscard]] std::expected<SceneInstance, core::Error> instance(InstanceId id) const;
    // Adds a mesh and its instances to mirror and scene, or nothing.
    Status insert(SceneMesh mesh, const std::vector<SceneInstance>& instances);
    Status insert(const SceneInstance& instance);
    // Makes the mirror show `next` instead of `now`; both are the same instance.
    Status mirrorChange(const SceneInstance& now, const SceneInstance& next);
    // Checks the placement of `after`, applies it and records the step.
    std::expected<PlacedInstance, core::Error> place(const SceneInstance& before,
                                                     SceneInstance after, std::string_view what);
    std::expected<PlacedInstance, core::Error>
    placeTransform(const SceneInstance& before, const Transform& transform, std::string_view what);
    std::expected<PlacedInstance, core::Error>
    placeMatrix(const SceneInstance& before, const glm::mat4& matrix, std::string_view what);
    [[nodiscard]] const Aabb& boundsOf(const SceneInstance& instance) const;

    Status revert(const MeshAdded& added);
    Status revert(const InstanceAdded& added);
    Status revert(const InstanceRemoved& removed);
    Status revert(const InstanceChanged& changed);
    Status revert(const MeshRenamed& renamed);
    Status revert(const Outside& outside);
    // Returns whether the geometry has another content than before.
    std::expected<bool, core::Error> revert(const MeshRemoved& removed,
                                            std::shared_ptr<const Mesh> geometry);
    void record(UndoStep step);

    Scene* scene_;
    SceneMirror* mirror_;
    std::deque<UndoStep> history_;  // newest last
    UndoGroup group_{kNoGroup};     // of the changes made now
    Whole whole_;
    std::optional<Together> together_;
    std::uint64_t lastWhole_{0};
    std::uint64_t lastNumber_{0};
    UndoGroup lastGroup_{kNoGroup};
    UndoGroup newestForgotten_{kNoGroup};  // of the groups that the history has dropped
};

// "lucy (#1)"
[[nodiscard]] std::string label(const SceneMesh& mesh);
[[nodiscard]] std::string label(const SceneInstance& instance);

}  // namespace rtx::scene
