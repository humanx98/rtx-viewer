#include "operations/scene_operations.hpp"

#include "operations/snapshot_file.hpp"
#include "scene/names.hpp"
#include "scene/transform.hpp"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <ranges>
#include <stdexcept>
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

[[nodiscard]] CameraDescription summarize(const scene::OrbitCamera& camera) {
    return {.position = camera.eye(),
            .target = camera.target,
            .distance = camera.distance,
            .yaw = glm::degrees(std::remainder(camera.yaw, glm::two_pi<float>())),
            .pitch = glm::degrees(camera.pitch)};
}

[[nodiscard]] std::chrono::local_seconds localTime() {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    try {
        return std::chrono::current_zone()->to_local(now);
    } catch (const std::runtime_error&) {  // the system has no data about time zones
        return std::chrono::local_seconds{now.time_since_epoch()};
    }
}

constexpr std::array<std::string_view, 6> kViewNames = {"the front", "the back", "the left",
                                                        "the right", "above",    "below"};

}  // namespace

bool onlyReads(const Operation& operation) noexcept {
    return std::holds_alternative<ListScene>(operation) ||
           std::holds_alternative<ListModels>(operation) ||
           std::holds_alternative<DescribeObject>(operation) ||
           std::holds_alternative<DescribeInstance>(operation) ||
           std::holds_alternative<DescribeSettings>(operation) ||
           std::holds_alternative<DescribeCamera>(operation);
}

bool isChange(const Outcome& outcome) noexcept {
    if (const auto* cleared = std::get_if<SceneCleared>(&outcome); cleared != nullptr) {
        return cleared->meshes > 0;
    }
    if (const auto* visibility = std::get_if<VisibilitySet>(&outcome); visibility != nullptr) {
        return visibility->changed;
    }
    if (const auto* setting = std::get_if<SettingChanged>(&outcome); setting != nullptr) {
        return setting->changed;
    }
    if (const auto* camera = std::get_if<CameraMoved>(&outcome); camera != nullptr) {
        return camera->changed;
    }
    return std::holds_alternative<MeshAdded>(outcome) ||
           std::holds_alternative<InstanceAdded>(outcome) ||
           std::holds_alternative<InstanceDeleted>(outcome) ||
           std::holds_alternative<MeshDeleted>(outcome) ||
           std::holds_alternative<ObjectRenamed>(outcome) ||
           std::holds_alternative<InstancePlaced>(outcome);
}

MeshSummary summarize(const scene::SceneMesh& mesh) {
    return {.id = mesh.id, .name = mesh.name, .triangles = mesh.geometry->triangleCount()};
}

InstanceSummary summarize(const scene::SceneInstance& instance) {
    return {.id = instance.id,
            .name = instance.name,
            .transform = instance.transform,
            .transformExact = instance.transformExact,
            .visible = instance.visible};
}

std::vector<InstanceSummary> summarize(const std::vector<scene::SceneInstance>& instances) {
    std::vector<InstanceSummary> result;
    result.reserve(instances.size());
    for (const scene::SceneInstance& instance : instances) {
        result.push_back(summarize(instance));
    }
    return result;
}

SceneOperations::SceneOperations(scene::SceneEditor& editor, Viewer& viewer,
                                 scene::ModelCatalog catalog, StartLoading startLoading)
    : editor_(&editor), viewer_(&viewer), catalog_(std::move(catalog)),
      startLoading_(std::move(startLoading)) {}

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
    if (const auto* change = std::get_if<ChangeSetting>(&operation); change != nullptr) {
        startChanging(*change);
        return;
    }
    finish(std::visit(
        [&]<class T>(const T& other) -> Result {
            if constexpr (std::is_same_v<T, AddMesh> || std::is_same_v<T, AddObject> ||
                          std::is_same_v<T, Undo> || std::is_same_v<T, ChangeSetting>) {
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
    for (ByHand& change : std::exchange(byHand_, {})) {
        editor_->recordOutside(std::move(change.what), std::move(change.before),
                               scene::SceneEditor::Belongs::Alone);
    }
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
    movement_.reset();  // the next movement is a new step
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
        if (const std::any* before = editor_->outsideToUndo(); before != nullptr) {
            result = undoOutside(*before);
            if (applying_) {
                return;
            }
            continue;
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
    auto change = editor_->undo(std::move(mesh));
    if (!change) {
        return std::unexpected(std::move(change.error()));
    }
    return undone(std::move(*change), {});
}

std::optional<Result> SceneOperations::undone(scene::UndoneChange change, std::string problem) {
    if (!undone_) {
        undone_ = ChangeUndone{
            .what = {}, .changes = 0, .problems = {}, .stepsLeft = 0, .changedSource = {}};
        lastWhole_.clear();
    }
    undone_->stepsLeft = change.stepsLeft;
    if (change.changedSource) {
        undone_->changedSource = std::move(change.changedSource);
    }
    if (!problem.empty()) {
        undone_->problems.push_back(std::move(problem));
    } else if (!change.partOfWhole || change.what != lastWhole_) {
        undone_->what += (undone_->changes == 0 ? "" : ", ") + change.what;
        ++undone_->changes;
    }
    lastWhole_ = change.partOfWhole ? std::move(change.what) : std::string{};
    if (change.groupContinues) {
        return std::nullopt;
    }
    if (undone_->changes == 0) {
        std::string text;
        for (const std::string& line : undone_->problems) {
            text += line + "\n";
        }
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            std::format("{}It stays as it is; the changes before it can still be "
                        "taken back ({} more).",
                        text, undone_->stepsLeft));
    }
    return Outcome{std::move(*undone_)};
}

std::optional<Result> SceneOperations::undoOutside(const std::any& before) {
    if (const auto* camera = std::any_cast<scene::OrbitCamera>(&before); camera != nullptr) {
        viewer_->setCamera(*camera);
        return undo(nullptr);
    }
    const auto* value = std::any_cast<SettingValue>(&before);
    if (value == nullptr) {
        return undo(nullptr);  // nobody records anything else
    }
    const auto applied = viewer_->apply(*value);
    if (!applied) {
        applying_ = Applying{.before = *value, .undo = true, .earlier = {}};
        return std::nullopt;
    }
    return settingUndone(*applied);
}

std::optional<Result> SceneOperations::settingUndone(const Viewer::Applied& result) {
    if (!result && result.error().code == core::ErrorCode::Busy) {
        std::string message = result.error().message;
        if (undone_ && undone_->changes > 0) {
            message += std::format(" {} later change(s) of the same message were taken back; undo "
                                   "can be repeated for the rest.",
                                   undone_->changes);
        }
        return core::makeError(core::ErrorCode::Busy, std::move(message));
    }
    auto change = editor_->undo();
    if (!change) {
        return std::unexpected(std::move(change.error()));
    }
    std::string problem;
    if (!result) {
        problem = std::format("This could not be taken back: {} ({}).", change->what,
                              result.error().message);
    }
    return undone(std::move(*change), std::move(problem));
}

void SceneOperations::settingApplied(Viewer::Applied result) {
    if (!applying_) {
        return;
    }
    const Applying change = std::move(*applying_);
    applying_.reset();
    if (change.undo) {
        continueUndo(settingUndone(result));
    } else {
        finish(settingChanged(change, result));
    }
}

void SceneOperations::startChanging(const ChangeSetting& operation) {
    const SettingsState state = viewer_->settings();
    const SettingInfo info = describeSetting(state, operation.setting);
    const auto choice = findChoice(state, info, operation.value);
    if (!choice) {
        finish(std::unexpected(choice.error()));
        return;
    }
    if (choice->value == info.value) {
        finish(SettingChanged{
            .setting = info, .before = info.value, .changed = false, .consequences = {}});
        return;
    }
    Applying change{.before = presentValue(state, choice->apply),
                    .undo = false,
                    .earlier = describeSettings(state)};
    const auto applied = viewer_->apply(choice->apply);
    if (!applied) {
        applying_ = std::move(change);
        return;
    }
    finish(settingChanged(change, *applied));
}

Result SceneOperations::settingChanged(const Applying& change, const Viewer::Applied& result) {
    if (!result) {
        return std::unexpected(result.error());
    }
    const SettingsState state = viewer_->settings();
    const SettingValue now = presentValue(state, change.before);
    const Setting setting = changedSetting(change.before, now);
    editor_->recordOutside(describeChange(state, change.before, now), change.before);
    SettingChanged changed{.setting = describeSetting(state, setting),
                           .before = {},
                           .changed = true,
                           .consequences = {}};
    for (const SettingInfo& earlier : change.earlier) {
        if (earlier.setting == setting) {
            changed.before = earlier.value;
            continue;
        }
        SettingInfo other = describeSetting(state, earlier.setting);
        if (other.value != earlier.value) {
            changed.consequences.push_back(std::move(other));
        }
    }
    return changed;
}

bool SceneOperations::undoing() const noexcept {
    return active_ != nullptr && !active_->steps.empty() &&
           std::holds_alternative<Undo>(active_->steps.back().operation);
}

void SceneOperations::cameraMovedByHand(const scene::OrbitCamera& before) {
    if (undoing()) {
        byHand_.push_back({.what = "camera movement", .before = before});
    } else if (!movement_ || !editor_->isNewest(*movement_)) {
        movement_ =
            editor_->recordOutside("camera movement", before, scene::SceneEditor::Belongs::Alone);
    }
}

void SceneOperations::settingChangedByHand(const SettingValue& before) {
    const SettingsState state = viewer_->settings();
    const SettingValue now = presentValue(state, before);
    if (sameValue(before, now)) {
        return;
    }
    if (undoing()) {
        byHand_.push_back({.what = describeChange(state, before, now), .before = before});
    } else {
        editor_->recordOutside(describeChange(state, before, now), before,
                               scene::SceneEditor::Belongs::Alone);
    }
}

Result SceneOperations::run(const DescribeSettings& /*operation*/) const {
    const SettingsState state = viewer_->settings();
    return SettingsDescription{.settings = describeSettings(state), .stats = state.stats};
}

Result SceneOperations::run(const DescribeCamera& /*operation*/) const {
    return summarize(viewer_->camera());
}

Result SceneOperations::run(const ClearScene& /*operation*/) {
    return editor_->clear().transform([](const scene::ClearedScene& cleared) -> Outcome {
        return SceneCleared{.meshes = cleared.meshes, .instances = cleared.instances};
    });
}

Result SceneOperations::run(const SetVisible& operation) {
    const auto id = editor_->resolveInstance(operation.instance);
    if (!id) {
        return std::unexpected(id.error());
    }
    const bool before = editor_->scene().find(*id)->visible;
    return editor_->setVisible(*id, operation.visible)
        .transform([&](const scene::SceneInstance& instance) -> Outcome {
            return VisibilitySet{.instance = summarize(instance),
                                 .changed = before != operation.visible};
        });
}

Result SceneOperations::move(std::expected<scene::CameraMove, core::Error> move, std::string what) {
    if (!move) {
        return std::unexpected(std::move(move.error()));
    }
    const scene::OrbitCamera before = viewer_->camera();
    const bool changed = move->camera != before;
    if (changed) {
        viewer_->setCamera(move->camera);
        editor_->recordOutside(std::move(what), before);
    }
    return CameraMoved{.camera = summarize(move->camera),
                       .changed = changed,
                       .pitchLimited = move->pitchLimited,
                       .targetMoved = move->targetMoved,
                       .hidden = {}};
}

Result SceneOperations::run(const PlaceCamera& operation) {
    return move(scene::placedAt(viewer_->camera(), operation.position), "camera position");
}

Result SceneOperations::run(const LookAt& operation) {
    return move(scene::lookingAt(viewer_->camera(), operation.point), "camera target");
}

Result SceneOperations::run(const Orbit& operation) {
    return move(scene::orbited(viewer_->camera(), operation.right, operation.up), "camera orbit");
}

Result SceneOperations::run(const ChangeDistance& operation) {
    if (!(operation.factor >= 1.0F) || !std::isfinite(operation.factor)) {
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "The factor must be at least 1: 2 is half as far for closer and "
                               "twice as far for farther.");
    }
    return move(scene::atDistance(viewer_->camera(),
                                  operation.closer ? 1.0F / operation.factor : operation.factor),
                operation.closer ? "camera closer" : "camera farther");
}

Result SceneOperations::run(const ViewFrom& operation) {
    return move(scene::viewedFrom(viewer_->camera(), operation.view),
                std::format("camera view from {}",
                            kViewNames.at(static_cast<std::size_t>(operation.view))));
}

Result SceneOperations::run(const FrameObject& operation) {
    const auto id = editor_->resolve(operation.object);
    if (!id) {
        return std::unexpected(id.error());
    }
    const scene::Scene& scene = editor_->scene();
    std::vector<scene::SceneInstance> shown;
    std::optional<std::string> hidden;
    if (const auto* instance = std::get_if<scene::InstanceId>(&*id); instance != nullptr) {
        shown.push_back(*scene.find(*instance));
        if (!shown.front().visible) {
            hidden = shown.front().name;
        }
    } else {
        shown = scene.instancesOf(std::get<scene::MeshId>(*id));
        std::erase_if(shown, [](const auto& one) { return !one.visible; });
        if (shown.empty()) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                std::format("The mesh {} has no visible instance.",
                            scene::label(*scene.find(std::get<scene::MeshId>(*id)))));
        }
    }
    std::optional<scene::Aabb> box;
    for (const scene::SceneInstance& instance : shown) {
        const scene::Aabb one =
            scene::transformedBounds(*scene.find(instance.mesh)->geometry, instance.placement);
        box = box ? scene::Aabb{.min = glm::min(box->min, one.min),
                                .max = glm::max(box->max, one.max)}
                  : one;
    }
    const std::string name = shown.size() == 1
                                 ? scene::label(shown.front())
                                 : scene::label(*scene.find(std::get<scene::MeshId>(*id)));
    return move(scene::framed(viewer_->camera(), *box, viewer_->aspectRatio()),
                "camera framing " + name)
        .transform([&](Outcome outcome) {
            std::get<CameraMoved>(outcome).hidden = std::move(hidden);
            return outcome;
        });
}

Result SceneOperations::run(const ResetCamera& /*operation*/) {
    return move(scene::CameraMove{.camera = viewer_->defaultCamera()}, "camera reset");
}

Result SceneOperations::run(const SaveSnapshot& operation) {
    std::string name;
    if (operation.name) {
        auto checked = snapshotName(*operation.name);
        if (!checked) {
            return std::unexpected(std::move(checked.error()));
        }
        name = std::move(*checked);
    } else {
        name = snapshotName(localTime());
    }
    auto picture = viewer_->takePicture();
    if (!picture) {
        return std::unexpected(std::move(picture.error()));
    }
    return writeSnapshot(viewer_->snapshotFolder(), name, picture->png)
        .transform([&](std::filesystem::path path) -> Outcome {
            return SnapshotSaved{
                .path = std::move(path), .width = picture->width, .height = picture->height};
        });
}

}  // namespace rtx::operations
