#include "scene/scene_editor.hpp"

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

std::expected<SceneObject, core::Error>
SceneEditor::add(const std::string& name, std::shared_ptr<const Mesh> mesh, Undoable undoable) {
    const auto taken = [&](std::string_view n) { return scene_->find(n) != nullptr; };
    auto added = insert(scene_->makeObject(uniqueName(name, taken), std::move(mesh)));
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
    record({.what = "delete " + label(*removed), .change = Removed{.object = *removed}});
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
            .change = Changed{.before = *before}});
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
            .change = Changed{.before = before}});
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

std::expected<void, core::Error> SceneEditor::revert(const UndoStep& step) {
    if (const auto* added = std::get_if<Added>(&step.change); added != nullptr) {
        if (auto result = mirror_->removeObject(added->id); !result) {
            return result;
        }
        (void)scene_->remove(added->id);
        return {};
    }
    if (const auto* removed = std::get_if<Removed>(&step.change); removed != nullptr) {
        return insert(removed->object).transform([](const SceneObject&) {});
    }
    const SceneObject& before = std::get<Changed>(step.change).before;
    const SceneObject* now = scene_->find(before.id);
    if (now != nullptr && now->placement != before.placement) {
        if (auto result = mirror_->setPlacement(before.id, before.placement); !result) {
            return result;
        }
    }
    (void)scene_->replace(before);
    return {};
}

std::expected<UndoneChange, core::Error> SceneEditor::undo() {
    if (history_.empty()) {
        return refuse("There is nothing to undo.");
    }
    if (auto reverted = revert(history_.back()); !reverted) {
        return std::unexpected(std::move(reverted.error()));
    }
    UndoneChange undone{.what = std::move(history_.back().what), .stepsLeft = history_.size() - 1};
    history_.pop_back();
    return undone;
}

}  // namespace rtx::scene
