#include "operations/scene_operations.hpp"

#include "scene/names.hpp"
#include "scene/transform.hpp"

#include <format>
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
    queue_.push_back({.operation = std::move(operation), .done = std::move(done)});
}

void SceneOperations::update() {
    while (!queue_.empty() && !loading()) {
        Request request = std::move(queue_.front());
        queue_.pop_front();
        if (const auto* add = std::get_if<AddMesh>(&request.operation); add != nullptr) {
            startAdding(*add, std::move(request.done));
            continue;
        }
        if (std::holds_alternative<Undo>(request.operation)) {
            startUndo(std::move(request.done));
            continue;
        }
        const Result result = std::visit(
            [&]<class T>(const T& operation) -> Result {
                if constexpr (std::is_same_v<T, AddMesh> || std::is_same_v<T, Undo>) {
                    std::unreachable();
                } else {
                    return run(operation);
                }
            },
            request.operation);
        request.done(result);
    }
}

void SceneOperations::startAdding(const AddMesh& add, Callback done) {
    const auto model = catalog_.find(add.model);
    if (!model) {
        done(std::unexpected(model.error()));
        return;
    }
    const scene::MeshSource source = scene::fileSource(model->path);
    if (const scene::SceneMesh* loaded = editor_->findMesh(source); loaded != nullptr) {
        done(MeshAlreadyLoaded{.mesh = summarize(*loaded)});
        return;
    }
    std::string name = scene::nameFromFile(model->path);
    if (add.name) {
        // Checked before the file is read, which can take long.
        auto available = editor_->availableName(*add.name);
        if (!available) {
            done(std::unexpected(std::move(available.error())));
            return;
        }
        name = std::move(*available);
    }
    loading_ = Loading{.name = std::move(name), .source = source, .done = std::move(done)};
    startLoading_(source);
}

void SceneOperations::startUndo(Callback done) {
    const auto source = editor_->meshToUndo();
    if (!source) {
        done(undo(nullptr));
        return;
    }
    // The history cannot change meanwhile: the queue waits.
    loading_ = Loading{.name = {}, .source = *source, .done = std::move(done)};
    startLoading_(*source);
}

void SceneOperations::modelLoaded(
    std::expected<std::shared_ptr<const scene::Mesh>, core::Error> mesh) {
    if (!loading_) {
        return;
    }
    const Loading finished = std::move(*loading_);
    loading_.reset();
    if (!finished.name) {
        if (!mesh) {
            finished.done(core::makeError(
                mesh.error().code,
                std::format("The deleted mesh cannot come back, because its model cannot be read "
                            "again ({}). File: {}\nNothing was changed; undo can be repeated.",
                            mesh.error().message, scene::describe(finished.source))));
            return;
        }
        finished.done(undo(std::move(*mesh)));
        return;
    }
    finished.done(
        std::move(mesh)
            .and_then([&](std::shared_ptr<const scene::Mesh> loaded) {
                return editor_->addMesh(*finished.name, std::move(loaded), finished.source);
            })
            .transform([&](const scene::AddedMesh& added) -> Outcome {
                return MeshAdded{.mesh = summarize(added.mesh),
                                 .instance = summarize(added.instance),
                                 .samePlace = summarize(editor_->samePlace(added.instance))};
            }));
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

Result SceneOperations::undo(std::shared_ptr<const scene::Mesh> mesh) {
    return editor_->undo(std::move(mesh)).transform([](scene::UndoneChange undone) -> Outcome {
        return ChangeUndone{.what = std::move(undone.what),
                            .stepsLeft = undone.stepsLeft,
                            .changedSource = std::move(undone.changedSource)};
    });
}

}  // namespace rtx::operations
