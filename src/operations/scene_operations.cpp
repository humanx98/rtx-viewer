#include "operations/scene_operations.hpp"

#include "scene/names.hpp"
#include "scene/transform.hpp"

#include <format>
#include <type_traits>
#include <utility>
#include <variant>

namespace rtx::operations {

namespace {

[[nodiscard]] Result placed(std::expected<scene::PlacedObject, core::Error> result,
                            PlacementPart part) {
    return std::move(result).transform([&](const scene::PlacedObject& p) -> Outcome {
        return ObjectPlaced{
            .object = summarize(p.object), .part = part, .skewRemoved = p.skewRemoved};
    });
}

}  // namespace

ObjectSummary summarize(const scene::SceneObject& object) {
    return {.id = object.id,
            .name = object.name,
            .transform = object.transform,
            .transformExact = object.transformExact,
            .triangles = object.mesh->triangleCount()};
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
        if (const auto* add = std::get_if<AddModel>(&request.operation); add != nullptr) {
            startAdding(*add, std::move(request.done));
            continue;
        }
        if (std::holds_alternative<Undo>(request.operation)) {
            startUndo(std::move(request.done));
            continue;
        }
        const Result result = std::visit(
            [&]<class T>(const T& operation) -> Result {
                if constexpr (std::is_same_v<T, AddModel> || std::is_same_v<T, Undo>) {
                    std::unreachable();
                } else {
                    return run(operation);
                }
            },
            request.operation);
        request.done(result);
    }
}

void SceneOperations::startAdding(const AddModel& add, Callback done) {
    const auto model = catalog_.find(add.model);
    if (!model) {
        done(std::unexpected(model.error()));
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
    const scene::MeshSource source = scene::fileSource(model->path);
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
                std::format("The deleted object cannot come back, because its model cannot be read "
                            "again ({}). File: {}\nNothing was changed; undo can be repeated.",
                            mesh.error().message, scene::describe(finished.source))));
            return;
        }
        finished.done(undo(std::move(*mesh)));
        return;
    }
    finished.done(std::move(mesh)
                      .and_then([&](std::shared_ptr<const scene::Mesh> loaded) {
                          return editor_->add(*finished.name, std::move(loaded), finished.source);
                      })
                      .transform([](const scene::SceneObject& object) -> Outcome {
                          return ObjectAdded{.object = summarize(object), .original = {}};
                      }));
}

Result SceneOperations::run(const ListObjects& /*operation*/) const {
    ObjectList list;
    for (const scene::SceneObject& object : editor_->scene().objects()) {
        list.objects.push_back(summarize(object));
    }
    return list;
}

Result SceneOperations::run(const DescribeObject& operation) const {
    return editor_->resolve(operation.object).transform([&](scene::ObjectId id) -> Outcome {
        const scene::SceneObject& object = *editor_->scene().find(id);
        return ObjectDescription{.summary = summarize(object),
                                 .vertices = object.mesh->positions.size(),
                                 .matrix = object.placement,
                                 .sceneBounds =
                                     scene::transformedBounds(*object.mesh, object.placement),
                                 .meshBounds = object.bounds};
    });
}

Result SceneOperations::run(const ListModels& /*operation*/) const {
    return ModelList{.models = catalog_.list(), .folder = catalog_.assetFolder()};
}

Result SceneOperations::run(const DuplicateObject& operation) {
    const auto id = editor_->resolve(operation.object);
    if (!id) {
        return std::unexpected(id.error());
    }
    const ObjectSummary original = summarize(*editor_->scene().find(*id));
    return editor_->duplicate(*id, operation.name)
        .transform([&](const scene::SceneObject& object) -> Outcome {
            return ObjectAdded{.object = summarize(object), .original = original};
        });
}

Result SceneOperations::run(const DeleteObject& operation) {
    return editor_->resolve(operation.object)
        .and_then([&](scene::ObjectId id) { return editor_->remove(id); })
        .transform([](const scene::SceneObject& object) -> Outcome {
            return ObjectDeleted{.object = summarize(object)};
        });
}

Result SceneOperations::run(const RenameObject& operation) {
    const auto id = editor_->resolve(operation.object);
    if (!id) {
        return std::unexpected(id.error());
    }
    const std::string oldName = editor_->scene().find(*id)->name;
    return editor_->rename(*id, operation.name)
        .transform([&](const scene::SceneObject& object) -> Outcome {
            return ObjectRenamed{.object = summarize(object), .oldName = oldName};
        });
}

Result SceneOperations::run(const ChangePosition& operation) {
    return placed(editor_->resolve(operation.object).and_then([&](scene::ObjectId id) {
        return editor_->changePosition(id, operation.value, operation.mode);
    }),
                  PlacementPart::Position);
}

Result SceneOperations::run(const ChangeRotation& operation) {
    return placed(editor_->resolve(operation.object).and_then([&](scene::ObjectId id) {
        return editor_->changeRotation(id, operation.degrees, operation.mode);
    }),
                  PlacementPart::Rotation);
}

Result SceneOperations::run(const ChangeScale& operation) {
    return placed(editor_->resolve(operation.object).and_then([&](scene::ObjectId id) {
        return editor_->changeScale(id, operation.factors, operation.mode);
    }),
                  PlacementPart::Scale);
}

Result SceneOperations::run(const SetMatrix& operation) {
    return placed(editor_->resolve(operation.object).and_then([&](scene::ObjectId id) {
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
