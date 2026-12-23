#pragma once

#include "core/error.hpp"
#include "operations/operation.hpp"
#include "scene/mesh_source.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"

#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rtx::operations {

using Result = std::expected<Outcome, core::Error>;

// Runs operations one after the other. Everything that is not chat text belongs here: finding
// objects and models, checks, results.
class SceneOperations {
public:
    using Callback = std::function<void(const Result&)>;
    // Starts loading a mesh; modelLoaded() must be called when it is done.
    using StartLoading = std::function<void(const scene::MeshSource&)>;

    // `editor` must outlive this object.
    SceneOperations(scene::SceneEditor& editor, scene::ModelCatalog catalog,
                    StartLoading startLoading);

    // Queues an operation. `done` is called from update() or modelLoaded().
    void submit(Operation operation, Callback done);

    // Runs the queue until it is empty or a model has to be loaded. Call it only when the scene
    // may change (no other loading, no switch of the backend).
    void update();

    void modelLoaded(std::expected<std::shared_ptr<const scene::Mesh>, core::Error> mesh);

    [[nodiscard]] bool loading() const noexcept { return loading_.has_value(); }
    [[nodiscard]] bool idle() const noexcept { return queue_.empty() && !loading(); }

private:
    struct Request {
        Operation operation;
        Callback done;
    };
    struct Loading {
        std::optional<std::string> name;  // of the new mesh; nothing: for undo
        scene::MeshSource source;
        Callback done;
    };

    void startAdding(const AddMesh& add, Callback done);
    // At once, or after loading a deleted mesh.
    void startUndo(Callback done);
    [[nodiscard]] Result undo(std::shared_ptr<const scene::Mesh> mesh);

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

    scene::SceneEditor* editor_;
    scene::ModelCatalog catalog_;
    StartLoading startLoading_;
    std::deque<Request> queue_;
    std::optional<Loading> loading_;
};

[[nodiscard]] MeshSummary summarize(const scene::SceneMesh& mesh);
[[nodiscard]] InstanceSummary summarize(const scene::SceneInstance& instance);
[[nodiscard]] std::vector<InstanceSummary>
summarize(const std::vector<scene::SceneInstance>& instances);

}  // namespace rtx::operations
