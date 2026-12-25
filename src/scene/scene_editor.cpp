#include "scene/scene_editor.hpp"

#include "scene/bounds.hpp"
#include "scene/names.hpp"
#include "scene/transform.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <ranges>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>

namespace rtx::scene {

namespace {

// Changes named in the description of several.
constexpr std::size_t kNamedChanges = 3;
// Meshes or instances named in an error message.
constexpr std::size_t kNamedObjects = 10;
// Volume of the unit box after the matrix, relative to its side lengths.
constexpr double kFlat = 1.0e-4;
// Angles after rotating further; smaller remainders come from rounding.
constexpr double kAngleSnap = 1.0e-5;
// Distance between positions that are the same for the user.
constexpr float kSamePlace = 1.0e-5F;

[[nodiscard]] std::unexpected<core::Error> refuse(std::string why) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(why));
}

[[nodiscard]] bool isFinite(const glm::vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] std::expected<void, core::Error> check(const Transform& transform) {
    if (!isFinite(transform.position) || !isFinite(transform.rotation) ||
        !isFinite(transform.scale)) {
        return refuse("The values must be finite numbers.");
    }
    for (int i = 0; i < 3; ++i) {
        if (std::abs(transform.position[i]) > SceneEditor::kLargestPosition) {
            return refuse(std::format("The position is too far away; the limit is {:.0f}.",
                                      SceneEditor::kLargestPosition));
        }
        const float scale = std::abs(transform.scale[i]);
        if (scale < SceneEditor::kSmallestScale || scale > SceneEditor::kLargestScale) {
            return refuse(std::format("The scale must be between {} and {:.0f} (or negative, to "
                                      "mirror); it would be {:.6g}.",
                                      SceneEditor::kSmallestScale, SceneEditor::kLargestScale,
                                      transform.scale[i]));
        }
    }
    return {};
}

[[nodiscard]] std::expected<void, core::Error> check(const glm::mat4& matrix) {
    for (int column = 0; column < 4; ++column) {
        if (!isFinite(glm::vec3{matrix[column]}) || !std::isfinite(matrix[column][3])) {
            return refuse("The values must be finite numbers.");
        }
        if (matrix[column][3] != (column == 3 ? 1.0F : 0.0F)) {
            return refuse("The last row of the matrix must be 0 0 0 1.");
        }
    }
    const glm::dmat3 linear{matrix};
    const double sides = glm::length(linear[0]) * glm::length(linear[1]) * glm::length(linear[2]);
    if (!(std::abs(glm::determinant(linear)) > kFlat * sides)) {
        return refuse("The matrix would flatten the object.");
    }
    return {};
}

// The matrix that gives a mesh with other bounds the same position, rotation, scale and skew.
[[nodiscard]] glm::mat4 movedPlacement(const SceneInstance& instance, const Aabb& from,
                                       const Aabb& to) {
    if (instance.transformExact) {
        return placementMatrix(instance.transform, to);
    }
    glm::mat4 moved{glm::dmat4{instance.placement} *
                    glm::inverse(glm::dmat4{normalizationMatrix(from)}) *
                    glm::dmat4{normalizationMatrix(to)}};
    for (int column = 0; column < 4; ++column) {
        moved[column][3] = column == 3 ? 1.0F : 0.0F;
    }
    return moved;
}

template <class T>
[[nodiscard]] std::string labels(std::span<const T> items) {
    std::string text;
    for (std::size_t i = 0; i < std::min(items.size(), kNamedObjects); ++i) {
        text += (i == 0 ? "" : ", ") + label(items[i]);
    }
    if (items.size() > kNamedObjects) {
        text += std::format(" and {} more", items.size() - kNamedObjects);
    }
    return text;
}

// " Meshes: lucy (#1)." or nothing.
template <class T>
[[nodiscard]] std::string listed(std::string_view kind, std::span<const T> items) {
    return items.empty() ? "" : std::format(" {}: {}.", kind, labels(items));
}

// Stands for the mirror while changes are collected.
class NoMirror final : public SceneMirror {
public:
    [[nodiscard]] Status addMesh(const SceneMesh& /*mesh*/) override { return {}; }
    [[nodiscard]] Status removeMesh(MeshId /*id*/) override { return {}; }
    [[nodiscard]] Status addInstances(std::span<const SceneInstance> /*instances*/) override {
        return {};
    }
    [[nodiscard]] Status setInstances(std::span<const SceneInstance> /*instances*/) override {
        return {};
    }
    [[nodiscard]] Status removeInstance(InstanceId /*id*/) override { return {}; }
    [[nodiscard]] Status setPlacement(InstanceId /*id*/, const glm::mat4& /*placement*/) override {
        return {};
    }
};

[[nodiscard]] std::vector<SceneInstance> visibleInstances(const Scene& scene) {
    std::vector<SceneInstance> visible;
    std::ranges::copy_if(scene.instances(), std::back_inserter(visible), &SceneInstance::visible);
    return visible;
}

}  // namespace

std::string label(const SceneMesh& mesh) {
    return std::format("{} (#{})", mesh.name, mesh.id.value);
}

std::string label(const SceneInstance& instance) {
    return std::format("{} (#{})", instance.name, instance.id.value);
}

std::optional<ObjectId> SceneEditor::lookUp(std::string_view reference) const {
    const auto byId = [&](std::string_view text) -> std::optional<ObjectId> {
        const auto id = parseNumber(text);
        if (id && scene_->find(MeshId{*id}) != nullptr) {
            return MeshId{*id};
        }
        if (id && scene_->find(InstanceId{*id}) != nullptr) {
            return InstanceId{*id};
        }
        return std::nullopt;
    };
    if (reference.starts_with('#')) {
        return byId(reference.substr(1));
    }
    if (const SceneMesh* mesh = scene_->findMesh(reference); mesh != nullptr) {
        return mesh->id;
    }
    if (const SceneInstance* found = scene_->findInstance(reference); found != nullptr) {
        return found->id;
    }
    return byId(reference);
}

std::expected<ObjectId, core::Error> SceneEditor::resolve(std::string_view reference) const {
    if (const auto found = lookUp(reference); found) {
        return *found;
    }
    return core::makeError(core::ErrorCode::NotFound,
                           std::format("There is no mesh or instance '{}'.{}{}{}", reference,
                                       scene_->empty() ? " The scene is empty." : "",
                                       listed("Meshes", scene_->meshes()),
                                       listed("Instances", scene_->instances())));
}

std::expected<MeshId, core::Error> SceneEditor::resolveMesh(std::string_view reference) const {
    const auto found = lookUp(reference);
    if (!found) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("There is no mesh '{}'.{}{}", reference,
                                           scene_->empty() ? " The scene is empty." : "",
                                           listed("Meshes", scene_->meshes())));
    }
    if (const auto* mesh = std::get_if<MeshId>(&*found); mesh != nullptr) {
        return *mesh;
    }
    const SceneInstance& other = *scene_->find(std::get<InstanceId>(*found));
    return refuse(std::format("{} is not a mesh but an instance of the mesh {}.", label(other),
                              label(*scene_->find(other.mesh))));
}

std::expected<InstanceId, core::Error>
SceneEditor::resolveInstance(std::string_view reference) const {
    const auto found = lookUp(reference);
    if (!found) {
        return core::makeError(
            core::ErrorCode::NotFound,
            std::format("There is no instance '{}'.{}{}", reference,
                        scene_->instances().empty() ? " The scene has no instances." : "",
                        listed("Instances", scene_->instances())));
    }
    if (const auto* id = std::get_if<InstanceId>(&*found); id != nullptr) {
        return *id;
    }
    const SceneMesh& mesh = *scene_->find(std::get<MeshId>(*found));
    const std::vector<SceneInstance> instances = scene_->instancesOf(mesh.id);
    return refuse(std::format("{} is a mesh and not an instance.{}", label(mesh),
                              instances.empty() ? " It has no instances."
                                                : listed("Its instances", std::span{instances})));
}

bool SceneEditor::nameTaken(std::string_view name) const {
    return scene_->findMesh(name) != nullptr || scene_->findInstance(name) != nullptr;
}

std::string SceneEditor::freeInstanceName(std::string_view mesh) const {
    std::vector<std::string_view> present;
    present.reserve(scene_->meshes().size() + scene_->instances().size());
    std::ranges::copy(scene_->meshes() | std::views::transform(&SceneMesh::name),
                      std::back_inserter(present));
    std::ranges::copy(scene_->instances() | std::views::transform(&SceneInstance::name),
                      std::back_inserter(present));
    return numberedName(mesh, present);
}

std::expected<std::string, core::Error>
SceneEditor::availableName(std::string_view name, std::optional<ObjectId> renamed) const {
    auto checked = checkedName(name);
    if (!checked) {
        return checked;
    }
    const auto taken = [&](const std::string& by) {
        return refuse(std::format("The name '{}' is taken by {}.", *checked, by));
    };
    if (const SceneMesh* other = scene_->findMesh(*checked);
        other != nullptr && renamed != ObjectId{other->id}) {
        return taken("the mesh " + label(*other));
    }
    if (const SceneInstance* other = scene_->findInstance(*checked);
        other != nullptr && renamed != ObjectId{other->id}) {
        return taken("the instance " + label(*other));
    }
    return checked;
}

const SceneMesh* SceneEditor::findMesh(const MeshSource& source) const {
    for (const SceneMesh& mesh : scene_->meshes()) {
        if (sameSource(mesh.source, source)) {
            return &mesh;
        }
    }
    return nullptr;
}

std::vector<SceneInstance> SceneEditor::samePlace(const SceneInstance& instance) const {
    std::vector<SceneInstance> found;
    for (const SceneInstance& other : scene_->instances()) {
        if (other.id != instance.id && other.visible &&
            glm::length(other.transform.position - instance.transform.position) <= kSamePlace) {
            found.push_back(other);
        }
    }
    return found;
}

std::expected<SceneInstance, core::Error> SceneEditor::instance(InstanceId id) const {
    const SceneInstance* found = scene_->find(id);
    if (found == nullptr) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("There is no instance #{}.", id.value));
    }
    return *found;
}

const Aabb& SceneEditor::boundsOf(const SceneInstance& instance) const {
    return scene_->find(instance.mesh)->bounds;
}

void SceneEditor::record(UndoStep step) {
    step.group = group_;
    if (whole_.number != 0) {
        step.what = whole_.what;
        step.whole = whole_.number;
    }
    step.number = ++lastNumber_;
    history_.push_back(std::move(step));
    if (!together_) {  // changes that are rolled back must not cost older steps
        shortenHistory();
    }
}

void SceneEditor::shortenHistory() {
    for (std::size_t steps = undoSteps(); steps > kUndoDepth; --steps) {
        // A group is never taken back in part.
        const UndoGroup oldest = history_.front().group;
        newestForgotten_ = std::max(newestForgotten_, oldest);
        do {
            history_.pop_front();
        } while (oldest != kNoGroup && !history_.empty() && history_.front().group == oldest);
    }
}

std::uint64_t SceneEditor::recordOutside(std::string what, std::any before, Belongs belongs) {
    const UndoGroup group = group_;
    Whole whole = whole_;
    if (belongs == Belongs::Alone) {
        endGroup();
    }
    record({.what = std::move(what), .change = Outside{.before = std::move(before)}});
    group_ = group;
    whole_ = std::move(whole);
    return lastNumber_;
}

const std::any* SceneEditor::outsideToUndo() const noexcept {
    if (history_.empty()) {
        return nullptr;
    }
    const auto* outside = std::get_if<Outside>(&history_.back().change);
    return outside == nullptr ? nullptr : &outside->before;
}

std::size_t SceneEditor::undoSteps() const noexcept {
    std::size_t steps = 0;
    UndoGroup previous = kNoGroup;
    for (const UndoStep& step : history_) {
        if (step.group == kNoGroup || step.group != previous) {
            ++steps;
        }
        previous = step.group;
    }
    return steps;
}

std::uint64_t SceneEditor::newestStepOf(UndoGroup group) const noexcept {
    if (group == kNoGroup || group <= newestForgotten_ || history_.empty() ||
        history_.back().group != group) {
        return 0;
    }
    // Steps of others can be between those of the group; undo stops there.
    bool interrupted = false;
    for (const UndoStep& step : history_ | std::views::reverse) {
        if (step.group != group) {
            interrupted = true;
        } else if (interrupted) {
            return 0;
        }
    }
    return history_.back().number;
}

SceneEditor::Status SceneEditor::insert(SceneMesh mesh,
                                        const std::vector<SceneInstance>& instances) {
    if (auto added = mirror_->addMesh(mesh); !added) {
        return added;
    }
    std::vector<SceneInstance> visible;
    std::ranges::copy_if(instances, std::back_inserter(visible), &SceneInstance::visible);
    if (!visible.empty()) {
        if (auto added = mirror_->addInstances(visible); !added) {
            std::ignore = mirror_->removeMesh(mesh.id);  // the first error is reported
            return added;
        }
    }
    scene_->insert(std::move(mesh));
    for (const SceneInstance& instance : instances) {
        scene_->insert(instance);
    }
    return {};
}

SceneEditor::Status SceneEditor::insert(const SceneInstance& instance) {
    if (instance.visible) {
        if (auto added = mirror_->addInstances(std::span{&instance, 1}); !added) {
            return added;
        }
    }
    scene_->insert(instance);
    return {};
}

SceneEditor::Status SceneEditor::mirrorChange(const SceneInstance& now, const SceneInstance& next) {
    if (now.visible && next.visible) {
        return now.placement == next.placement ? Status{}
                                               : mirror_->setPlacement(next.id, next.placement);
    }
    if (now.visible) {
        return mirror_->removeInstance(next.id);
    }
    return next.visible ? mirror_->addInstances(std::span{&next, 1}) : Status{};
}

std::expected<AddedMesh, core::Error> SceneEditor::addMesh(const std::string& name,
                                                           std::shared_ptr<const Mesh> geometry,
                                                           MeshSource source, Undoable undoable) {
    const auto taken = [&](std::string_view n) { return nameTaken(n); };
    SceneMesh mesh = makeMesh(MeshId{scene_->nextId()}, uniqueName(name, taken),
                              std::move(geometry), std::move(source));
    SceneInstance first =
        makeInstance(InstanceId{mesh.id.value + 1}, freeInstanceName(mesh.name), mesh);
    if (auto inserted = insert(mesh, {first}); !inserted) {
        return std::unexpected(std::move(inserted.error()));
    }
    if (undoable == Undoable::Yes) {
        record({.what = "add mesh " + label(mesh), .change = MeshAdded{.id = mesh.id}});
    }
    return AddedMesh{.mesh = std::move(mesh), .instance = std::move(first)};
}

std::expected<SceneInstance, core::Error>
SceneEditor::addInstance(MeshId mesh, const std::optional<std::string>& name, Undoable undoable) {
    const SceneMesh* of = scene_->find(mesh);
    if (of == nullptr) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("There is no mesh #{}.", mesh.value));
    }
    std::string given;
    if (name) {
        auto available = availableName(*name);
        if (!available) {
            return std::unexpected(std::move(available.error()));
        }
        given = std::move(*available);
    } else {
        given = freeInstanceName(of->name);
    }
    SceneInstance added = makeInstance(InstanceId{scene_->nextId()}, std::move(given), *of);
    if (auto inserted = insert(added); !inserted) {
        return std::unexpected(std::move(inserted.error()));
    }
    if (undoable == Undoable::Yes) {
        record({.what = "add instance " + label(added), .change = InstanceAdded{.id = added.id}});
    }
    return added;
}

std::expected<RemovedMesh, core::Error> SceneEditor::remove(MeshId id) {
    const SceneMesh* found = scene_->find(id);
    if (found == nullptr) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("There is no mesh #{}.", id.value));
    }
    if (auto result = mirror_->removeMesh(id); !result) {
        return std::unexpected(std::move(result.error()));
    }
    RemovedMesh removed{.mesh = *found, .instances = 0};
    MeshRemoved step{.mesh = *found, .instances = scene_->instancesOf(id)};
    step.mesh.geometry.reset();
    removed.instances = step.instances.size();
    (void)scene_->remove(id);
    record({.what = std::format("delete mesh {} with {} instance{}", label(removed.mesh),
                                removed.instances, removed.instances == 1 ? "" : "s"),
            .change = std::move(step)});
    return removed;
}

std::expected<SceneInstance, core::Error> SceneEditor::remove(InstanceId id) {
    auto removed = instance(id);
    if (!removed) {
        return removed;
    }
    if (removed->visible) {
        if (auto result = mirror_->removeInstance(id); !result) {
            return std::unexpected(std::move(result.error()));
        }
    }
    (void)scene_->remove(id);
    record({.what = "delete instance " + label(*removed),
            .change = InstanceRemoved{.instance = *removed}});
    return removed;
}

std::expected<ClearedScene, core::Error> SceneEditor::clear() {
    const ClearedScene cleared{.meshes = scene_->meshes().size(),
                               .instances = scene_->instances().size()};
    if (cleared.meshes == 0) {
        return cleared;
    }
    const auto plural = [](std::size_t count, std::string_view one, std::string_view several) {
        return std::format("{} {}", count, count == 1 ? one : several);
    };
    const UndoGroup group = group_;
    Whole whole = std::exchange(
        whole_,
        newWhole(std::format("clear the scene: {}, {}", plural(cleared.meshes, "mesh", "meshes"),
                             plural(cleared.instances, "instance", "instances"))));
    if (group_ == kNoGroup) {
        group_ = newGroup();
    }
    // The history does not keep geometry, but a failure in the middle has to be taken back.
    std::vector<std::shared_ptr<const Mesh>> removed;
    std::optional<core::Error> problem;
    while (!scene_->empty() && !problem) {
        const SceneMesh& last = scene_->meshes().back();
        removed.push_back(last.geometry);
        if (auto result = remove(last.id); !result) {
            removed.pop_back();
            problem = std::move(result.error());
        }
    }
    group_ = group;
    whole_ = std::move(whole);
    if (!problem) {
        return cleared;
    }
    while (!removed.empty()) {
        std::ignore = undo(std::move(removed.back()));  // the first error is reported
        removed.pop_back();
    }
    return std::unexpected(std::move(*problem));
}

std::expected<SceneInstance, core::Error> SceneEditor::setVisible(InstanceId id, bool visible) {
    const auto before = instance(id);
    if (!before || before->visible == visible) {
        return before;
    }
    SceneInstance after = *before;
    after.visible = visible;
    if (auto result = mirrorChange(*before, after); !result) {
        return std::unexpected(std::move(result.error()));
    }
    (void)scene_->replace(after);
    record({.what = std::format("{} {}", visible ? "show" : "hide", label(*before)),
            .change = InstanceChanged{.before = *before}});
    return after;
}

std::expected<std::string, core::Error> SceneEditor::rename(ObjectId id, std::string_view name) {
    auto available = availableName(name, id);
    if (!available) {
        return available;
    }
    const auto what = [&](const std::string& before) {
        return std::format("rename {} to {}", before, *available);
    };
    if (const auto* meshId = std::get_if<MeshId>(&id); meshId != nullptr) {
        const SceneMesh* mesh = scene_->find(*meshId);
        if (mesh == nullptr) {
            return core::makeError(core::ErrorCode::NotFound,
                                   std::format("There is no mesh #{}.", meshId->value));
        }
        record({.what = what(label(*mesh)),
                .change = MeshRenamed{.id = *meshId, .before = mesh->name}});
        (void)scene_->rename(*meshId, *available);
        return available;
    }
    const auto before = instance(std::get<InstanceId>(id));
    if (!before) {
        return std::unexpected(before.error());
    }
    SceneInstance after = *before;
    after.name = *available;
    (void)scene_->replace(std::move(after));
    record({.what = what(label(*before)), .change = InstanceChanged{.before = *before}});
    return available;
}

std::expected<PlacedInstance, core::Error>
SceneEditor::place(const SceneInstance& before, SceneInstance after, std::string_view what) {
    if (auto checked = check(after.transform); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    if (auto result = mirrorChange(before, after); !result) {
        return std::unexpected(std::move(result.error()));
    }
    (void)scene_->replace(after);
    record({.what = std::format("{} of {}", what, label(before)),
            .change = InstanceChanged{.before = before}});
    const bool skewRemoved = !before.transformExact && after.transformExact;
    return PlacedInstance{.instance = std::move(after), .skewRemoved = skewRemoved};
}

std::expected<PlacedInstance, core::Error> SceneEditor::placeTransform(const SceneInstance& before,
                                                                       const Transform& transform,
                                                                       std::string_view what) {
    SceneInstance after = before;
    after.transform = transform;
    after.transformExact = true;
    after.placement = placementMatrix(transform, boundsOf(before));
    return place(before, std::move(after), what);
}

std::expected<PlacedInstance, core::Error> SceneEditor::placeMatrix(const SceneInstance& before,
                                                                    const glm::mat4& matrix,
                                                                    std::string_view what) {
    if (auto checked = check(matrix); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    const SplitPlacement split = splitPlacement(matrix, boundsOf(before));
    SceneInstance after = before;
    after.placement = matrix;
    after.transform = split.transform;
    after.transformExact = split.exact;
    return place(before, std::move(after), what);
}

std::expected<PlacedInstance, core::Error>
SceneEditor::changePosition(InstanceId id, const glm::vec3& value, ChangeMode mode) {
    const auto before = instance(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    Transform transform = before->transform;
    transform.position = mode == ChangeMode::Set ? value : transform.position + value;
    if (before->transformExact) {
        return placeTransform(*before, transform, "position");
    }
    // The matrix keeps its skew: only its translation changes.
    glm::mat4 matrix = before->placement;
    matrix[3] += glm::vec4{transform.position - before->transform.position, 0.0F};
    return placeMatrix(*before, matrix, "position");
}

std::expected<PlacedInstance, core::Error>
SceneEditor::changeRotation(InstanceId id, const glm::vec3& degrees, ChangeMode mode) {
    const auto before = instance(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    if (!isFinite(degrees)) {
        return refuse("The values must be finite numbers.");
    }
    if (mode == ChangeMode::Change && !before->transformExact) {
        return placeMatrix(*before, rotatedPlacement(before->placement, degrees, boundsOf(*before)),
                           "rotation");
    }
    Transform transform = before->transform;
    transform.rotation =
        mode == ChangeMode::Set
            ? degrees
            : rotationAngles(rotationMatrix(degrees) * rotationMatrix(transform.rotation),
                             kAngleSnap);
    return placeTransform(*before, transform, "rotation");
}

std::expected<PlacedInstance, core::Error>
SceneEditor::changeScale(InstanceId id, const glm::vec3& factors, ChangeMode mode) {
    const auto before = instance(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    if (mode == ChangeMode::Change && !before->transformExact) {
        return placeMatrix(*before, scaledPlacement(before->placement, factors, boundsOf(*before)),
                           "scale");
    }
    Transform transform = before->transform;
    transform.scale = mode == ChangeMode::Set ? factors : transform.scale * factors;
    return placeTransform(*before, transform, "scale");
}

std::expected<PlacedInstance, core::Error> SceneEditor::setMatrix(InstanceId id,
                                                                  const glm::mat4& matrix) {
    const auto before = instance(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    auto placed = placeMatrix(*before, matrix, "matrix");
    if (placed) {
        placed->skewRemoved = false;  // the whole matrix was replaced on purpose
    }
    return placed;
}

SceneEditor::Status SceneEditor::revert(const MeshAdded& added) {
    if (auto result = mirror_->removeMesh(added.id); !result) {
        return result;
    }
    (void)scene_->remove(added.id);
    return {};
}

SceneEditor::Status SceneEditor::revert(const InstanceAdded& added) {
    if (const SceneInstance* now = scene_->find(added.id); now != nullptr && now->visible) {
        if (auto result = mirror_->removeInstance(added.id); !result) {
            return result;
        }
    }
    (void)scene_->remove(added.id);
    return {};
}

SceneEditor::Status SceneEditor::revert(const InstanceRemoved& removed) {
    return insert(removed.instance);
}

SceneEditor::Status SceneEditor::revert(const InstanceChanged& changed) {
    const SceneInstance& before = changed.before;
    const SceneInstance* now = scene_->find(before.id);
    if (now != nullptr) {
        if (auto result = mirrorChange(*now, before); !result) {
            return result;
        }
    }
    (void)scene_->replace(before);
    return {};
}

SceneEditor::Status SceneEditor::revert(const MeshRenamed& renamed) {
    (void)scene_->rename(renamed.id, renamed.before);
    return {};
}

SceneEditor::Status SceneEditor::revert(const Outside& /*outside*/) {
    return {};  // the caller has done it
}

std::expected<bool, core::Error> SceneEditor::revert(const MeshRemoved& removed,
                                                     std::shared_ptr<const Mesh> geometry) {
    if (geometry == nullptr) {
        return core::makeError(
            core::ErrorCode::NotFound,
            std::format("The model of {} has to be loaded again.", label(removed.mesh)));
    }
    SceneMesh mesh =
        makeMesh(removed.mesh.id, removed.mesh.name, std::move(geometry), removed.mesh.source);
    const Aabb from = removed.mesh.bounds;
    const Aabb to = mesh.bounds;
    const bool changed = mesh.fingerprint != removed.mesh.fingerprint;
    const auto adapt = [&](SceneInstance& instance) {
        if (changed && instance.mesh == removed.mesh.id) {
            instance.placement = movedPlacement(instance, from, to);
        }
    };
    std::vector<SceneInstance> instances = removed.instances;
    std::ranges::for_each(instances, adapt);
    if (auto inserted = insert(std::move(mesh), instances); !inserted) {
        return std::unexpected(std::move(inserted.error()));
    }
    // The older placements were made for the old bounds.
    for (UndoStep& step : history_) {
        if (auto* change = std::get_if<InstanceChanged>(&step.change); change != nullptr) {
            adapt(change->before);
        } else if (auto* gone = std::get_if<InstanceRemoved>(&step.change); gone != nullptr) {
            adapt(gone->instance);
        }
    }
    return changed;
}

std::optional<MeshSource> SceneEditor::meshToUndo() const {
    if (history_.empty()) {
        return std::nullopt;
    }
    const auto* removed = std::get_if<MeshRemoved>(&history_.back().change);
    return removed == nullptr ? std::nullopt : std::optional{removed->mesh.source};
}

bool SceneEditor::undoesSeveral() const noexcept {
    return history_.size() > 1 && history_.back().group != kNoGroup &&
           history_.back().group == history_[history_.size() - 2].group;
}

std::expected<UndoneChange, core::Error> SceneEditor::undo(std::shared_ptr<const Mesh> geometry) {
    if (history_.empty()) {
        return refuse("There is nothing to undo.");
    }
    const UndoStep& step = history_.back();
    const UndoGroup group = step.group;
    UndoneChange undone{.what = step.what,
                        .whole = step.whole,
                        .stepsLeft = 0,
                        .changedSource = {},
                        .groupContinues = false};
    const Status reverted = std::visit(
        [&]<class T>(const T& change) -> Status {
            if constexpr (std::is_same_v<T, MeshRemoved>) {
                return revert(change, std::move(geometry)).transform([&](bool changed) {
                    if (changed) {
                        undone.changedSource = change.mesh.source;
                    }
                });
            } else {
                return revert(change);
            }
        },
        step.change);
    if (!reverted) {
        return std::unexpected(reverted.error());
    }
    if (together_ && history_.size() == together_->kept) {
        together_->undone.push_back(std::move(history_.back()));
        --together_->kept;
    }
    history_.pop_back();
    undone.stepsLeft = undoSteps();
    undone.groupContinues =
        group != kNoGroup && !history_.empty() && history_.back().group == group;
    return undone;
}

void SceneEditor::beginTogether() {
    static NoMirror nobody;  // has no state
    together_ =
        Together{.before = *scene_, .mirror = mirror_, .kept = history_.size(), .undone = {}};
    mirror_ = &nobody;
}

void SceneEditor::rollBack() {
    if (!together_) {
        return;
    }
    Together start = std::move(*together_);
    together_.reset();
    mirror_ = start.mirror;
    *scene_ = std::move(start.before);
    while (history_.size() > start.kept) {
        history_.pop_back();
    }
    while (!start.undone.empty()) {
        history_.push_back(std::move(start.undone.back()));
        start.undone.pop_back();
    }
}

std::expected<void, core::Error> SceneEditor::commit(std::string_view kind) {
    if (!together_) {
        return {};
    }
    const std::size_t kept = together_->kept;
    mirror_ = together_->mirror;
    if (auto result = passOn(together_->before); !result) {
        rollBack();
        return result;
    }
    const auto first = history_.begin() + static_cast<std::ptrdiff_t>(kept);
    together_.reset();
    if (!kind.empty() && first != history_.end()) {
        std::size_t changes = 0;
        std::string names;
        std::uint64_t previous = 0;
        for (auto step = first; step != history_.end(); ++step) {
            if (step->whole != 0 && step->whole == previous) {
                continue;
            }
            previous = step->whole;
            if (++changes <= kNamedChanges) {
                names += (changes == 1 ? "" : ", ") + step->what;
            }
        }
        if (changes > kNamedChanges) {
            names += std::format(" and {} more", changes - kNamedChanges);
        }
        const Whole whole = newWhole(
            std::format("{} of {} change{}: {}", kind, changes, changes == 1 ? "" : "s", names));
        for (auto step = first; step != history_.end(); ++step) {
            step->what = whole.what;
            step->whole = whole.number;
        }
    }
    shortenHistory();
    return {};
}

SceneEditor::Status SceneEditor::passOn(const Scene& before) {
    std::vector<MeshId> added;
    const auto fail = [&](Status problem) {
        for (const MeshId id : added) {
            std::ignore = mirror_->removeMesh(id);  // the first error is reported
        }
        return problem;
    };
    for (const SceneMesh& mesh : scene_->meshes()) {
        if (before.find(mesh.id) == nullptr) {
            if (auto result = mirror_->addMesh(mesh); !result) {
                return fail(std::move(result));
            }
            added.push_back(mesh.id);
        }
    }
    const std::vector<SceneInstance> visible = visibleInstances(*scene_);
    const auto sameToRenderer = [](const SceneInstance& a, const SceneInstance& b) {
        return a.id == b.id && a.placement == b.placement;
    };
    if (!std::ranges::equal(visible, visibleInstances(before), sameToRenderer)) {
        if (auto result = mirror_->setInstances(visible); !result) {
            return fail(std::move(result));
        }
    }
    for (const SceneMesh& mesh : before.meshes()) {
        if (scene_->find(mesh.id) == nullptr) {
            // No instance uses it any more. The mirror shows the new scene already, so a failure
            // here only keeps memory and is no reason to go back.
            std::ignore = mirror_->removeMesh(mesh.id);
        }
    }
    return {};
}

}  // namespace rtx::scene
