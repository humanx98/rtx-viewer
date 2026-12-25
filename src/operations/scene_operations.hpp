#pragma once

#include "core/error.hpp"
#include "operations/operation.hpp"
#include "operations/viewer.hpp"
#include "scene/mesh_source.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"

#include <any>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::operations {

using Result = std::expected<Outcome, core::Error>;

// One operation of a batch as it was run: with the names that references stood for.
struct Step {
    Operation operation;
    Result result;
};

// The most entries of a list (specs/014-operation-lists/research.md).
inline constexpr std::size_t kLongestList = 1000;

struct ListFailure {
    std::optional<std::size_t> entry;  // index; nothing: it is about the whole list
    core::Error error;
};
struct ListResult {
    std::vector<Step> steps;             // up to the failed one; empty when nothing was run
    std::optional<ListFailure> failure;  // then nothing of the list remains
};

// How many of the steps have changed something.
[[nodiscard]] std::size_t countChanges(std::span<const Step> steps);

// Why `operation` cannot be in a list; nothing: it can.
[[nodiscard]] std::optional<std::string> notInList(const Operation& operation);

// Runs operations one after the other. Everything that is not chat text belongs here: finding
// objects and models, checks, results, and one history for scene, camera and settings.
class SceneOperations {
public:
    using Callback = std::function<void(const Result&)>;
    // The steps up to the end or to the first failure, which is then the last one.
    using BatchCallback = std::function<void(const std::vector<Step>&)>;
    // Starts loading a mesh; modelLoaded() must be called when it is done.
    using StartLoading = std::function<void(const scene::MeshSource&)>;

    // `editor` and `viewer` must outlive this object.
    SceneOperations(scene::SceneEditor& editor, Viewer& viewer, scene::ModelCatalog catalog,
                    StartLoading startLoading);

    // Queues an operation. `done` is called from update() or modelLoaded().
    void submit(Operation operation, Callback done);

    // Queues operations that belong together, not empty: they run in their order with nothing
    // between them, end at the first failure and are one step for undo. References are more lenient
    // than in submit(): a mesh stands for its instance that the batch added last, or for its only
    // one.
    void submitBatch(std::vector<Operation> operations, BatchCallback done) {
        submitBatch(std::move(operations), editor_->newGroup(), std::move(done));
    }
    // For several batches that are one step for undo.
    void submitBatch(std::vector<Operation> operations, scene::UndoGroup group, BatchCallback done);
    // Called after every entry of a list that was carried out, with its index, while the scene is
    // as the entry left it. It can begin again with 0.
    using Observer = std::function<void(std::size_t, const Step&)>;
    using ListCallback = std::function<void(const ListResult&)>;
    // Queues a list, not empty: all of it takes effect at once, or nothing. References are as in
    // submitBatch(). Models that are missing are loaded before.
    void submitList(std::vector<Operation> operations, scene::UndoGroup group, Observer observer,
                    ListCallback done);
    [[nodiscard]] scene::UndoGroup newGroup() noexcept { return editor_->newGroup(); }

    // A number for the change that undo takes back next; 0: there is none.
    [[nodiscard]] std::uint64_t newestChange() const noexcept { return editor_->newestStep(); }
    // The same when one undo takes back all changes of `group`; otherwise 0.
    [[nodiscard]] std::uint64_t newestChange(scene::UndoGroup group) const noexcept {
        return editor_->newestStepOf(group);
    }

    // Runs the queue until it is empty or something takes longer. Call it only when the scene
    // may change (no other loading, no switch of the backend).
    void update();

    void modelLoaded(std::expected<std::shared_ptr<const scene::Mesh>, core::Error> mesh);
    // The end of a Viewer::apply() that took longer.
    void settingApplied(Viewer::Applied result);

    // What the user does without the chat. `before`: the camera before this movement; movements
    // with nothing else between them are one step for undo.
    void cameraMovedByHand(const scene::OrbitCamera& before);
    // The viewer has the new value already.
    void settingChangedByHand(const SettingValue& before);

    // A model is being loaded or a setting is being applied.
    [[nodiscard]] bool loading() const noexcept { return loading_ || applying_; }
    [[nodiscard]] bool idle() const noexcept { return queue_.empty() && !active_ && !loading(); }

    [[nodiscard]] const scene::Scene& scene() const noexcept { return editor_->scene(); }
    [[nodiscard]] const scene::ModelCatalog& catalog() const noexcept { return catalog_; }

private:
    struct LoadedModel {
        scene::MeshSource source;
        std::shared_ptr<const scene::Mesh> geometry;
    };
    struct List {
        scene::UndoGroup group{0};
        Observer observer;
        ListCallback done;
        std::vector<LoadedModel> models;   // loaded for it
        std::size_t waiting{0};            // the entry that needs the model being loaded
        std::vector<SettingValue> before;  // of the settings it has changed
    };
    struct Request {
        std::vector<Operation> operations;
        std::optional<scene::UndoGroup> batch;  // nothing: a single operation
        BatchCallback done;
        std::vector<Step> steps;               // finished
        std::vector<scene::InstanceId> added;  // by a batch, the last one at the end
        std::unique_ptr<List> list;            // null: not a list
    };
    enum class LoadFor : std::uint8_t { Adding, Undo, List };
    struct Loading {
        LoadFor purpose{LoadFor::Adding};
        std::string name;  // of the new mesh
        scene::MeshSource source;
    };
    struct Applying {
        SettingValue before;
        bool undo{false};
        std::vector<SettingInfo> earlier;  // all settings before the change
    };

    // Starts the next operation of `active_`; finish() follows at once or after loading.
    void startNext();
    void finish(Result result);
    // From the first entry; again when a model has been loaded.
    void runList();
    // One entry: its result, or the model that it needs.
    [[nodiscard]] std::variant<Result, Loading> runEntry(Operation& operation);
    void takeBackList(const scene::OrbitCamera& camera);
    void finishList(std::optional<ListFailure> failure);
    // Others where a new instance is. Not looked for in a list, which normally places it next.
    [[nodiscard]] std::vector<InstanceSummary> samePlace(const scene::SceneInstance& added) const;
    // Remembers what the batch has added.
    void noteAdded(const Result& result);
    // What neither loads nor waits.
    [[nodiscard]] Result runNow(const Operation& operation);
    // Replaces what only a batch may write.
    void resolveReferences(Operation& operation) const;
    [[nodiscard]] Operation resolveAdd(const AddObject& add) const;
    // The result, or what has to be loaded for it.
    [[nodiscard]] std::variant<Result, Loading> prepareAdding(const AddMesh& add) const;
    [[nodiscard]] Result addLoaded(const Loading& loading, std::shared_ptr<const scene::Mesh> mesh);
    void startLoading(Loading loading);
    // At once, or after loading a deleted mesh. Continues until the whole batch is taken back.
    void startUndo();
    // Takes back until there is a result or a mesh has to be loaded.
    void continueUndo(std::optional<Result> result);
    // One change. Returns nothing when more changes belong to it.
    [[nodiscard]] std::optional<Result> undo(std::shared_ptr<const scene::Mesh> mesh);
    // Counts what the editor has taken back. Returns nothing when more changes belong to it.
    [[nodiscard]] std::optional<Result> undone(scene::UndoneChange change, std::string problem);
    // Nothing: it takes longer.
    [[nodiscard]] std::optional<Result> undoOutside(const std::any& before);
    [[nodiscard]] std::optional<Result> settingUndone(const Viewer::Applied& result);

    [[nodiscard]] bool undoing() const noexcept;
    // The end of an undo: tells the renderer what was collected.
    void finishUndo(Result result);
    // Nothing: it takes longer.
    [[nodiscard]] std::optional<Result> change(const ChangeSetting& operation);
    [[nodiscard]] Result settingChanged(const Applying& change, const Viewer::Applied& result);
    // Moves the camera and records it as `what`.
    [[nodiscard]] Result move(std::expected<scene::CameraMove, core::Error> move, std::string what);

    [[nodiscard]] Result describe(scene::InstanceId id) const;
    [[nodiscard]] Result run(const ListScene& operation) const;
    [[nodiscard]] Result run(const DescribeObject& operation) const;
    [[nodiscard]] Result run(const DescribeInstance& operation) const;
    [[nodiscard]] Result run(const ListModels& operation) const;
    [[nodiscard]] Result run(const AddInstance& operation);
    [[nodiscard]] Result run(const DeleteInstance& operation);
    [[nodiscard]] Result run(const DeleteMesh& operation);
    [[nodiscard]] Result run(const RenameObject& operation);
    [[nodiscard]] Result run(const ChangePosition& operation);
    [[nodiscard]] Result run(const ChangeRotation& operation);
    [[nodiscard]] Result run(const ChangeScale& operation);
    [[nodiscard]] Result run(const SetMatrix& operation);
    [[nodiscard]] Result run(const DescribeSettings& operation) const;
    [[nodiscard]] Result run(const DescribeCamera& operation) const;
    [[nodiscard]] Result run(const ClearScene& operation);
    [[nodiscard]] Result run(const SetVisible& operation);
    [[nodiscard]] Result run(const PlaceCamera& operation);
    [[nodiscard]] Result run(const LookAt& operation);
    [[nodiscard]] Result run(const Orbit& operation);
    [[nodiscard]] Result run(const ChangeDistance& operation);
    [[nodiscard]] Result run(const ViewFrom& operation);
    [[nodiscard]] Result run(const FrameObject& operation);
    [[nodiscard]] Result run(const ResetCamera& operation);
    [[nodiscard]] Result run(const SaveSnapshot& operation);

    scene::SceneEditor* editor_;
    Viewer* viewer_;
    scene::ModelCatalog catalog_;
    StartLoading startLoading_;
    std::deque<Request> queue_;
    std::unique_ptr<Request> active_;
    std::optional<ChangeUndone> undone_;  // so far, of a batch that is being taken back
    std::uint64_t lastWhole_{0};          // of UndoneChange::whole
    std::optional<Loading> loading_;
    std::optional<Applying> applying_;
    std::optional<std::uint64_t> movement_;  // the step of the last movement by hand
    // Changes by hand while an undo waits for something: recorded after it, so that it takes back
    // the right step.
    struct ByHand {
        std::string what;
        std::any before;
    };
    std::vector<ByHand> byHand_;
};

[[nodiscard]] MeshSummary summarize(const scene::SceneMesh& mesh);
[[nodiscard]] InstanceSummary summarize(const scene::SceneInstance& instance);
[[nodiscard]] std::vector<InstanceSummary>
summarize(const std::vector<scene::SceneInstance>& instances);

}  // namespace rtx::operations
