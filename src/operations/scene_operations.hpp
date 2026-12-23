#pragma once

#include "core/error.hpp"
#include "operations/operation.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"

#include <deque>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace rtx::operations {

using Result = std::expected<Outcome, core::Error>;

// Runs operations one after the other. Everything that is not chat text belongs here: finding
// objects and models, checks, results.
class SceneOperations {
public:
    using Callback = std::function<void(const Result&)>;
    // Starts loading a model file; modelLoaded() must be called when it is done.
    using StartLoading = std::function<void(const std::filesystem::path&)>;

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
        std::string name;  // of the new object
        Callback done;
    };

    void startAdding(const AddModel& add, Callback done);

    [[nodiscard]] Result run(const ListObjects& operation) const;
    [[nodiscard]] Result run(const DescribeObject& operation) const;
    [[nodiscard]] Result run(const ListModels& operation) const;
    [[nodiscard]] Result run(const DuplicateObject& operation);
    [[nodiscard]] Result run(const DeleteObject& operation);
    [[nodiscard]] Result run(const RenameObject& operation);
    [[nodiscard]] Result run(const ChangePosition& operation);
    [[nodiscard]] Result run(const ChangeRotation& operation);
    [[nodiscard]] Result run(const ChangeScale& operation);
    [[nodiscard]] Result run(const SetMatrix& operation);
    [[nodiscard]] Result run(const Undo& operation);

    scene::SceneEditor* editor_;
    scene::ModelCatalog catalog_;
    StartLoading startLoading_;
    std::deque<Request> queue_;
    std::optional<Loading> loading_;
};

[[nodiscard]] ObjectSummary summarize(const scene::SceneObject& object);

}  // namespace rtx::operations
