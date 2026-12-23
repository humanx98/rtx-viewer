#include "operations/scene_operations.hpp"

#include "scene/names.hpp"
#include "scene/transform.hpp"

#include <algorithm>
#include <format>
#include <ranges>
#include <type_traits>
#include <utility>
#include <variant>

namespace rtx::operations {

namespace {

[[nodiscard]] Result placed(std::expected<scene::PlacedInstance, core::Error> result,
                            PlacementPart part) {
    return std::move(result).transform([&](const scene::PlacedInstance& p) -> Outcome {
        return InstancePlaced{
            .instance = summarize(p.instance), .part = part, .skewRemoved = p.skewRemoved};
    });
}

}  // namespace

MeshSummary summarize(const scene::SceneMesh& mesh) {
    return {.id = mesh.id, .name = mesh.name, .triangles = mesh.geometry->triangleCount()};
}

InstanceSummary summarize(const scene::SceneInstance& instance) {
    return {.id = instance.id,
            .name = instance.name,
            .transform = instance.transform,
            .transformExact = instance.transformExact};
}

std::vector<InstanceSummary> summarize(const std::vector<scene::SceneInstance>& instances) {
    std::vector<InstanceSummary> result;
    result.reserve(instances.size());
    for (const scene::SceneInstance& instance : instances) {
        result.push_back(summarize(instance));
    }
    return result;
}

SceneOperations::SceneOperations(scene::SceneEditor& editor, scene::ModelCatalog catalog,
                                 StartLoading startLoading)
    : editor_(&editor), catalog_(std::move(catalog)), startLoading_(std::move(startLoading)) {}

void SceneOperations::submit(Operation operation, Callback done) {
    queue_.push_back({.operations = {std::move(operation)},
                      .batch = std::nullopt,
                      .done = [done = std::move(done)](
                                  const std::vector<Step>& steps) { done(steps.front().result); },
                      .steps = {},
                      .added = {}});
}

void SceneOperations::submitBatch(std::vector<Operation> operations, scene::UndoGroup group,
                                  BatchCallback done) {
    queue_.push_back({.operations = std::move(operations),
                      .batch = group,
                      .done = std::move(done),
                      .steps = {},
                      .added = {}});
}

void SceneOperations::update() {
    while (!loading() && (active_ || !queue_.empty())) {
        if (!active_) {
            active_ = std::make_unique<Request>(std::move(queue_.front()));
            queue_.pop_front();
            if (active_->batch) {
                editor_->beginGroup(*active_->batch);
            }
        }
        startNext();
    }
}

void SceneOperations::startNext() {
    active_->steps.push_back(
        {.operation = active_->operations[active_->steps.size()], .result = Outcome{}});
    Operation& operation = active_->steps.back().operation;
    if (active_->batch) {
        resolveReferences(operation);
    }
    if (const auto* add = std::get_if<AddObject>(&operation); add != nullptr) {
        operation = resolveAdd(*add);
    }
    if (const auto* add = std::get_if<AddMesh>(&operation); add != nullptr) {
        startAdding(*add);
        return;
    }
    if (std::holds_alternative<Undo>(operation)) {
        startUndo();
        return;
    }
    finish(std::visit(
        [&]<class T>(const T& other) -> Result {
            if constexpr (std::is_same_v<T, AddMesh> || std::is_same_v<T, AddObject> ||
                          std::is_same_v<T, Undo>) {
                std::unreachable();
            } else {
                return run(other);
            }
        },
        operation));
}

void SceneOperations::finish(Result result) {
    if (result) {
        if (const auto* mesh = std::get_if<MeshAdded>(&*result); mesh != nullptr) {
            active_->added.push_back(mesh->instance.id);
        } else if (const auto* added = std::get_if<InstanceAdded>(&*result); added != nullptr) {
            active_->added.push_back(added->instance.id);
        }
    }
    const bool last = !result || active_->steps.size() == active_->operations.size();
    active_->steps.back().result = std::move(result);
    if (!last) {
        return;  // update() goes on
    }
    if (active_->batch) {
        editor_->endGroup();
    }
    const auto finished = std::move(active_);  // the callback may submit more
    finished->done(finished->steps);
}

void SceneOperations::resolveReferences(Operation& operation) const {
    std::visit(
        [&]<class T>(T& any) {
            if constexpr (requires { any.instance; }) {
                const scene::SceneMesh* mesh = editor_->scene().findMesh(any.instance);
                if (mesh == nullptr) {
                    return;
                }
                const auto instances = editor_->scene().instancesOf(mesh->id);
                for (const scene::InstanceId added : active_->added | std::views::reverse) {
                    const auto found =
                        std::ranges::find(instances, added, &scene::SceneInstance::id);
                    if (found != instances.end()) {
                        any.instance = found->name;
                        return;
                    }
                }
                if (instances.size() == 1) {
                    any.instance = instances.front().name;
                }
            }
        },
        operation);
}

Operation SceneOperations::resolveAdd(const AddObject& add) const {
    const scene::SceneMesh* loaded = editor_->scene().findMesh(add.model);
    if (loaded == nullptr) {
        // The mesh can have another name than its model.
        if (const auto model = catalog_.find(add.model); model) {
            loaded = editor_->findMesh(scene::fileSource(model->path));
        }
    }
    if (loaded != nullptr) {
        return AddInstance{.mesh = loaded->name, .name = add.name};
    }
    return AddMesh{.model = add.model, .name = add.name};
}

void SceneOperations::startAdding(const AddMesh& add) {
    const auto model = catalog_.find(add.model);
    if (!model) {
        finish(std::unexpected(model.error()));
        return;
    }
    const scene::MeshSource source = scene::fileSource(model->path);
    if (const scene::SceneMesh* loaded = editor_->findMesh(source); loaded != nullptr) {
        finish(MeshAlreadyLoaded{.mesh = summarize(*loaded)});
        return;
    }
    std::string name = scene::nameFromFile(model->path);
    if (add.name) {
        // Checked before the file is read, which can take long.
        auto available = editor_->availableName(*add.name);
        if (!available) {
            finish(std::unexpected(std::move(available.error())));
            return;
        }
        name = std::move(*available);
    }
    loading_ = Loading{.name = std::move(name), .source = source};
    startLoading_(source);
}

void SceneOperations::startUndo() {
    undone_.reset();
    continueUndo(std::nullopt);
}

void SceneOperations::continueUndo(std::optional<Result> result) {
    while (!result) {
        if (const auto source = editor_->meshToUndo(); source) {
            // The history cannot change meanwhile: the queue waits.
            loading_ = Loading{.name = {}, .source = *source};
            startLoading_(*source);
            return;
        }
        result = undo(nullptr);
    }
    finish(std::move(*result));
}

void SceneOperations::modelLoaded(
    std::expected<std::shared_ptr<const scene::Mesh>, core::Error> mesh) {
    if (!loading_) {
        return;
    }
    const Loading finished = std::move(*loading_);
    loading_.reset();
    if (finished.name) {
        finish(std::move(mesh)
                   .and_then([&](std::shared_ptr<const scene::Mesh> loaded) {
                       return editor_->addMesh(*finished.name, std::move(loaded), finished.source);
                   })
                   .transform([&](const scene::AddedMesh& added) -> Outcome {
                       return MeshAdded{.mesh = summarize(added.mesh),
                                        .instance = summarize(added.instance),
                                        .samePlace = summarize(editor_->samePlace(added.instance))};
                   }));
        return;
    }
    if (!mesh) {
        std::string message = std::format(
            "The deleted mesh cannot come back, because its model cannot be read again ({}). File: "
            "{}\n",
            mesh.error().message, scene::describe(finished.source));
        message += undone_ ? std::format("{} later change(s) of the same message were taken back; "
                                         "undo can be repeated for the rest.",
                                         undone_->changes)
                           : "Nothing was changed; undo can be repeated.";
        finish(core::makeError(mesh.error().code, std::move(message)));
        return;
    }
    continueUndo(undo(std::move(*mesh)));
}

Result SceneOperations::run(const ListScene& /*operation*/) const {
    SceneList list;
    for (const scene::SceneMesh& mesh : editor_->scene().meshes()) {
        list.meshes.push_back({.mesh = summarize(mesh),
                               .instances = summarize(editor_->scene().instancesOf(mesh.id))});
    }
    return list;
}

Result SceneOperations::describe(scene::InstanceId id) const {
    const scene::SceneInstance& instance = *editor_->scene().find(id);
    const scene::SceneMesh& mesh = *editor_->scene().find(instance.mesh);
    return InstanceDescription{.summary = summarize(instance),
                               .mesh = summarize(mesh),
                               .vertices = mesh.geometry->positions.size(),
                               .matrix = instance.placement,
                               .bounds =
                                   scene::transformedBounds(*mesh.geometry, instance.placement)};
}

Result SceneOperations::run(const DescribeObject& operation) const {
    const auto id = editor_->resolve(operation.object);
    if (!id) {
        return std::unexpected(id.error());
    }
    if (const auto* instance = std::get_if<scene::InstanceId>(&*id); instance != nullptr) {
        return describe(*instance);
    }
    const scene::SceneMesh& mesh = *editor_->scene().find(std::get<scene::MeshId>(*id));
    return MeshDescription{.summary = summarize(mesh),
                           .vertices = mesh.geometry->positions.size(),
                           .source = mesh.source,
                           .bounds = mesh.bounds,
                           .instances = summarize(editor_->scene().instancesOf(mesh.id))};
}

Result SceneOperations::run(const DescribeInstance& operation) const {
    return editor_->resolveInstance(operation.instance).and_then([&](scene::InstanceId id) {
        return describe(id);
    });
}

Result SceneOperations::run(const ListModels& /*operation*/) const {
    return ModelList{.models = catalog_.list(), .folder = catalog_.assetFolder()};
}

Result SceneOperations::run(const AddInstance& operation) {
    const auto mesh = editor_->resolveMesh(operation.mesh);
    if (!mesh) {
        core::Error error = mesh.error();
        if (error.code == core::ErrorCode::NotFound && catalog_.find(operation.mesh)) {
            error.message +=
                std::format(" The model '{}' exists but is not loaded.", operation.mesh);
        }
        return std::unexpected(std::move(error));
    }
    return editor_->addInstance(*mesh, operation.name)
        .transform([&](const scene::SceneInstance& instance) -> Outcome {
            return InstanceAdded{.instance = summarize(instance),
                                 .samePlace = summarize(editor_->samePlace(instance))};
        });
}

Result SceneOperations::run(const DeleteInstance& operation) {
    return editor_->resolveInstance(operation.instance)
        .and_then([&](scene::InstanceId id) { return editor_->remove(id); })
        .transform([&](const scene::SceneInstance& instance) -> Outcome {
            const scene::Scene& scene = editor_->scene();
            return InstanceDeleted{.instance = summarize(instance),
                                   .mesh = summarize(*scene.find(instance.mesh)),
                                   .instancesLeft = scene.instancesOf(instance.mesh).size()};
        });
}

Result SceneOperations::run(const DeleteMesh& operation) {
    return editor_->resolveMesh(operation.mesh)
        .and_then([&](scene::MeshId id) { return editor_->remove(id); })
        .transform([](const scene::RemovedMesh& removed) -> Outcome {
            return MeshDeleted{.mesh = summarize(removed.mesh), .instances = removed.instances};
        });
}

Result SceneOperations::run(const RenameObject& operation) {
    const auto id = editor_->resolve(operation.object);
    if (!id) {
        return std::unexpected(id.error());
    }
    std::string oldName =
        std::visit([&](const auto& kind) { return editor_->scene().find(kind)->name; }, *id);
    return editor_->rename(*id, operation.name).transform([&](std::string name) -> Outcome {
        return ObjectRenamed{.id = *id, .name = std::move(name), .oldName = std::move(oldName)};
    });
}

Result SceneOperations::run(const ChangePosition& operation) {
    return placed(editor_->resolveInstance(operation.instance).and_then([&](scene::InstanceId id) {
        return editor_->changePosition(id, operation.value, operation.mode);
    }),
                  PlacementPart::Position);
}

Result SceneOperations::run(const ChangeRotation& operation) {
    return placed(editor_->resolveInstance(operation.instance).and_then([&](scene::InstanceId id) {
        return editor_->changeRotation(id, operation.degrees, operation.mode);
    }),
                  PlacementPart::Rotation);
}

Result SceneOperations::run(const ChangeScale& operation) {
    return placed(editor_->resolveInstance(operation.instance).and_then([&](scene::InstanceId id) {
        return editor_->changeScale(id, operation.factors, operation.mode);
    }),
                  PlacementPart::Scale);
}

Result SceneOperations::run(const SetMatrix& operation) {
    return placed(editor_->resolveInstance(operation.instance).and_then([&](scene::InstanceId id) {
        return editor_->setMatrix(id, operation.matrix);
    }),
                  PlacementPart::Matrix);
}

std::optional<Result> SceneOperations::undo(std::shared_ptr<const scene::Mesh> mesh) {
    auto undone = editor_->undo(std::move(mesh));
    if (!undone) {
        return std::unexpected(std::move(undone.error()));
    }
    if (!undone_) {
        undone_ = ChangeUndone{.what = {}, .changes = 0, .stepsLeft = 0, .changedSource = {}};
    }
    undone_->what += (undone_->changes == 0 ? "" : ", ") + undone->what;
    ++undone_->changes;
    undone_->stepsLeft = undone->stepsLeft;
    if (undone->changedSource) {
        undone_->changedSource = std::move(undone->changedSource);
    }
    if (undone->groupContinues) {
        return std::nullopt;
    }
    return Outcome{std::move(*undone_)};
}

}  // namespace rtx::operations
