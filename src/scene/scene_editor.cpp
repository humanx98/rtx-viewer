#include "scene/scene_editor.hpp"

#include "scene/bounds.hpp"
#include "scene/names.hpp"
#include "scene/transform.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace rtx::scene {

namespace {

// Objects named in an error message.
constexpr std::size_t kNamedObjects = 10;
// Volume of the unit box after the matrix, relative to its side lengths.
constexpr double kFlat = 1.0e-4;
// Angles after rotating further; smaller remainders come from rounding.
constexpr double kAngleSnap = 1.0e-5;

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
[[nodiscard]] glm::mat4 movedPlacement(const glm::mat4& placement, const Transform& transform,
                                       bool transformExact, const Aabb& from, const Aabb& to) {
    if (transformExact) {
        return placementMatrix(transform, to);
    }
    glm::mat4 moved{glm::dmat4{placement} * glm::inverse(glm::dmat4{normalizationMatrix(from)}) *
                    glm::dmat4{normalizationMatrix(to)}};
    for (int column = 0; column < 4; ++column) {
        moved[column][3] = column == 3 ? 1.0F : 0.0F;
    }
    return moved;
}

}  // namespace

std::string label(const SceneObject& object) {
    return std::format("{} (#{})", object.name, object.id.value);
}

std::expected<ObjectId, core::Error> SceneEditor::resolve(std::string_view reference) const {
    const SceneObject* found = nullptr;
    if (reference.starts_with('#')) {
        if (const auto id = parseNumber(reference.substr(1)); id) {
            found = scene_->find(ObjectId{*id});
        }
    } else {
        found = scene_->find(reference);
        if (const auto id = parseNumber(reference); found == nullptr && id) {
            found = scene_->find(ObjectId{*id});
        }
    }
    if (found != nullptr) {
        return found->id;
    }
    std::string text = std::format("There is no object '{}'.", reference);
    if (scene_->empty()) {
        text += " The scene is empty.";
    } else {
        text += " Objects: ";
        const auto objects = scene_->objects();
        for (std::size_t i = 0; i < std::min(objects.size(), kNamedObjects); ++i) {
            text += (i == 0 ? "" : ", ") + label(objects[i]);
        }
        text += objects.size() > kNamedObjects
                    ? std::format(" and {} more.", objects.size() - kNamedObjects)
                    : ".";
    }
    return core::makeError(core::ErrorCode::NotFound, std::move(text));
}

std::expected<std::string, core::Error>
SceneEditor::availableName(std::string_view name, std::optional<ObjectId> renamed) const {
    auto checked = checkedName(name);
    if (!checked) {
        return checked;
    }
    if (const SceneObject* other = scene_->find(*checked);
        other != nullptr && other->id != renamed) {
        return refuse(std::format("The name '{}' is taken by {}.", *checked, label(*other)));
    }
    return checked;
}

std::expected<SceneObject, core::Error> SceneEditor::object(ObjectId id) const {
    const SceneObject* found = scene_->find(id);
    if (found == nullptr) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("There is no object #{}.", id.value));
    }
    return *found;
}

void SceneEditor::record(UndoStep step) {
    history_.push_back(std::move(step));
    if (history_.size() > kUndoDepth) {
        history_.pop_front();
    }
}

std::expected<SceneObject, core::Error> SceneEditor::insert(SceneObject object) {
    if (auto added = mirror_->addObject(object); !added) {
        return std::unexpected(std::move(added.error()));
    }
    return scene_->insert(std::move(object));
}

std::expected<SceneObject, core::Error> SceneEditor::add(const std::string& name,
                                                         std::shared_ptr<const Mesh> mesh,
                                                         MeshSource source, Undoable undoable) {
    const auto taken = [&](std::string_view n) { return scene_->find(n) != nullptr; };
    auto added =
        insert(scene_->makeObject(uniqueName(name, taken), std::move(mesh), std::move(source)));
    if (added && undoable == Undoable::Yes) {
        record({.what = "add " + label(*added), .change = Added{.id = added->id}});
    }
    return added;
}

std::expected<SceneObject, core::Error>
SceneEditor::duplicate(ObjectId id, const std::optional<std::string>& name) {
    const auto original = object(id);
    if (!original) {
        return original;
    }
    SceneObject copy = *original;
    copy.id = scene_->nextId();
    if (name) {
        auto available = availableName(*name);
        if (!available) {
            return std::unexpected(std::move(available.error()));
        }
        copy.name = std::move(*available);
    } else {
        copy.name =
            uniqueName(copy.name, [&](std::string_view n) { return scene_->find(n) != nullptr; });
    }
    auto added = insert(std::move(copy));
    if (added) {
        record({.what = std::format("duplicate {} as {}", label(*original), label(*added)),
                .change = Added{.id = added->id}});
    }
    return added;
}

std::expected<SceneObject, core::Error> SceneEditor::remove(ObjectId id) {
    auto removed = object(id);
    if (!removed) {
        return removed;
    }
    if (auto result = mirror_->removeObject(id); !result) {
        return std::unexpected(std::move(result.error()));
    }
    (void)scene_->remove(id);
    record({.what = "delete " + label(*removed),
            .change = Removed{.state = stateOf(*removed),
                              .source = removed->source,
                              .meshFingerprint = removed->meshFingerprint,
                              .bounds = removed->bounds}});
    return removed;
}

std::expected<SceneObject, core::Error> SceneEditor::rename(ObjectId id, std::string_view name) {
    const auto before = object(id);
    if (!before) {
        return before;
    }
    auto available = availableName(name, id);
    if (!available) {
        return std::unexpected(std::move(available.error()));
    }
    SceneObject after = *before;
    after.name = std::move(*available);
    (void)scene_->replace(after);
    record({.what = std::format("rename {} to {}", label(*before), after.name),
            .change = Changed{.before = stateOf(*before)}});
    return after;
}

std::expected<PlacedObject, core::Error>
SceneEditor::place(const SceneObject& before, SceneObject after, std::string_view what) {
    if (auto checked = check(after.transform); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    if (auto result = mirror_->setPlacement(after.id, after.placement); !result) {
        return std::unexpected(std::move(result.error()));
    }
    (void)scene_->replace(after);
    record({.what = std::format("{} of {}", what, label(before)),
            .change = Changed{.before = stateOf(before)}});
    const bool skewRemoved = !before.transformExact && after.transformExact;
    return PlacedObject{.object = std::move(after), .skewRemoved = skewRemoved};
}

std::expected<PlacedObject, core::Error> SceneEditor::placeTransform(const SceneObject& before,
                                                                     const Transform& transform,
                                                                     std::string_view what) {
    SceneObject after = before;
    after.transform = transform;
    after.transformExact = true;
    after.placement = placementMatrix(transform, before.bounds);
    return place(before, std::move(after), what);
}

std::expected<PlacedObject, core::Error> SceneEditor::placeMatrix(const SceneObject& before,
                                                                  const glm::mat4& matrix,
                                                                  std::string_view what) {
    if (auto checked = check(matrix); !checked) {
        return std::unexpected(std::move(checked.error()));
    }
    const SplitPlacement split = splitPlacement(matrix, before.bounds);
    SceneObject after = before;
    after.placement = matrix;
    after.transform = split.transform;
    after.transformExact = split.exact;
    return place(before, std::move(after), what);
}

std::expected<PlacedObject, core::Error>
SceneEditor::changePosition(ObjectId id, const glm::vec3& value, ChangeMode mode) {
    const auto before = object(id);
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

std::expected<PlacedObject, core::Error>
SceneEditor::changeRotation(ObjectId id, const glm::vec3& degrees, ChangeMode mode) {
    const auto before = object(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    if (!isFinite(degrees)) {
        return refuse("The values must be finite numbers.");
    }
    if (mode == ChangeMode::Change && !before->transformExact) {
        return placeMatrix(*before, rotatedPlacement(before->placement, degrees, before->bounds),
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

std::expected<PlacedObject, core::Error>
SceneEditor::changeScale(ObjectId id, const glm::vec3& factors, ChangeMode mode) {
    const auto before = object(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    if (mode == ChangeMode::Change && !before->transformExact) {
        return placeMatrix(*before, scaledPlacement(before->placement, factors, before->bounds),
                           "scale");
    }
    Transform transform = before->transform;
    transform.scale = mode == ChangeMode::Set ? factors : transform.scale * factors;
    return placeTransform(*before, transform, "scale");
}

std::expected<PlacedObject, core::Error> SceneEditor::setMatrix(ObjectId id,
                                                                const glm::mat4& matrix) {
    const auto before = object(id);
    if (!before) {
        return std::unexpected(before.error());
    }
    auto placed = placeMatrix(*before, matrix, "matrix");
    if (placed) {
        placed->skewRemoved = false;  // the whole matrix was replaced on purpose
    }
    return placed;
}

SceneEditor::State SceneEditor::stateOf(const SceneObject& object) {
    return {.id = object.id,
            .name = object.name,
            .placement = object.placement,
            .transform = object.transform,
            .transformExact = object.transformExact};
}

void SceneEditor::restore(SceneObject& object, const State& state) {
    object.id = state.id;
    object.name = state.name;
    object.placement = state.placement;
    object.transform = state.transform;
    object.transformExact = state.transformExact;
}

std::shared_ptr<const Mesh> SceneEditor::meshInUse(const MeshSource& source,
                                                   std::uint64_t meshFingerprint) const {
    for (const SceneObject& object : scene_->objects()) {
        if (object.meshFingerprint == meshFingerprint && object.source == source) {
            return object.mesh;
        }
    }
    return nullptr;
}

std::expected<void, core::Error> SceneEditor::revert(const Added& added) {
    if (auto result = mirror_->removeObject(added.id); !result) {
        return result;
    }
    (void)scene_->remove(added.id);
    return {};
}

std::expected<void, core::Error> SceneEditor::revert(const Changed& changed) {
    auto now = object(changed.before.id);
    if (!now) {
        return std::unexpected(std::move(now.error()));
    }
    if (now->placement != changed.before.placement) {
        if (auto result = mirror_->setPlacement(now->id, changed.before.placement); !result) {
            return result;
        }
    }
    restore(*now, changed.before);
    (void)scene_->replace(std::move(*now));
    return {};
}

std::expected<bool, core::Error> SceneEditor::revert(const Removed& removed,
                                                     std::shared_ptr<const Mesh> mesh) {
    if (auto used = meshInUse(removed.source, removed.meshFingerprint); used != nullptr) {
        mesh = std::move(used);
    }
    if (mesh == nullptr) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("The model of {} (#{}) has to be loaded again.",
                                           removed.state.name, removed.state.id.value));
    }
    SceneObject object = scene_->makeObject(removed.state.name, std::move(mesh), removed.source);
    const Aabb bounds = object.bounds;
    const bool changed = object.meshFingerprint != removed.meshFingerprint;
    State state = removed.state;
    if (changed) {
        state.placement = movedPlacement(state.placement, state.transform, state.transformExact,
                                         removed.bounds, bounds);
        // Another deleted copy may already have brought the new content back.
        if (auto used = meshInUse(removed.source, object.meshFingerprint); used != nullptr) {
            object.mesh = std::move(used);
        }
    }
    restore(object, state);
    if (auto inserted = insert(std::move(object)); !inserted) {
        return std::unexpected(std::move(inserted.error()));
    }
    if (changed) {
        // The older placements of this object were made for the old bounds.
        for (UndoStep& step : history_) {
            if (auto* change = std::get_if<Changed>(&step.change);
                change != nullptr && change->before.id == state.id) {
                State& before = change->before;
                before.placement = movedPlacement(before.placement, before.transform,
                                                  before.transformExact, removed.bounds, bounds);
            }
        }
    }
    return changed;
}

std::optional<MeshSource> SceneEditor::meshToUndo() const {
    if (history_.empty()) {
        return std::nullopt;
    }
    const auto* removed = std::get_if<Removed>(&history_.back().change);
    if (removed == nullptr || meshInUse(removed->source, removed->meshFingerprint) != nullptr) {
        return std::nullopt;
    }
    return removed->source;
}

std::expected<UndoneChange, core::Error> SceneEditor::undo(std::shared_ptr<const Mesh> mesh) {
    if (history_.empty()) {
        return refuse("There is nothing to undo.");
    }
    const UndoStep& step = history_.back();
    UndoneChange undone{.what = step.what, .stepsLeft = history_.size() - 1, .changedSource = {}};
    std::expected<void, core::Error> reverted;
    if (const auto* removed = std::get_if<Removed>(&step.change); removed != nullptr) {
        reverted = revert(*removed, std::move(mesh)).transform([&](bool changed) {
            if (changed) {
                undone.changedSource = removed->source;
            }
        });
    } else if (const auto* added = std::get_if<Added>(&step.change); added != nullptr) {
        reverted = revert(*added);
    } else {
        reverted = revert(std::get<Changed>(step.change));
    }
    if (!reverted) {
        return std::unexpected(std::move(reverted.error()));
    }
    history_.pop_back();
    return undone;
}

}  // namespace rtx::scene
