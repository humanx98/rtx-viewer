#pragma once

#include "core/error.hpp"
#include "operations/operation.hpp"
#include "operations/viewer.hpp"
#include "scene/mesh_source.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"

#include <any>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rtx::operations {

using Result = std::expected<Outcome, core::Error>;

// One operation of a batch as it was run: with the names that references stood for.
struct Step {
    Operation operation;
    Result result;
};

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
    [[nodiscard]] scene::UndoGroup newGroup() noexcept { return editor_->newGroup(); }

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
    struct Request {
        std::vector<Operation> operations;
        std::optional<scene::UndoGroup> batch;  // nothing: a single operation
        BatchCallback done;
        std::vector<Step> steps;               // finished
        std::vector<scene::InstanceId> added;  // by a batch, the last one at the end
    };
    struct Loading {
        std::optional<std::string> name;  // of the new mesh; nothing: for undo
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
    // Replaces what only a batch may write.
    void resolveReferences(Operation& operation) const;
    [[nodiscard]] Operation resolveAdd(const AddObject& add) const;
    void startAdding(const AddMesh& add);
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
    void startChanging(const ChangeSetting& operation);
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
    std::string lastWhole_;               // of UndoneChange::partOfWhole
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
