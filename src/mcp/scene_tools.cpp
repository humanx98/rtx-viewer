#include "mcp/scene_tools.hpp"

#include "scene/transform.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

// prompts/scene_tools.txt (cmake/EmbedText.cmake).
namespace rtx::embedded {
extern const std::string_view kSceneToolsPrompt;
}  // namespace rtx::embedded

namespace rtx::mcp {

namespace {

namespace json = core::json;
namespace ops = operations;
using json::Array;
using json::Object;
using json::Value;

constexpr std::size_t kMostInstances = 100;       // in one answer
constexpr std::size_t kMostVertices = 3'000'000;  // read for the boxes of one answer

constexpr std::string_view kNothing =
    R"({"type":"object","properties":{},"additionalProperties":false})";
constexpr std::string_view kObject =
    R"({"type":"object","properties":{"object":{"type":"string","description":"Name or #id of a mesh or an instance"}},"required":["object"],"additionalProperties":false})";
constexpr std::string_view kInstance =
    R"({"type":"object","properties":{"instance":{"type":"string","description":"Name or #id"}},"required":["instance"],"additionalProperties":false})";
constexpr std::string_view kVector =
    R"({"type":"object","properties":{"instance":{"type":"string","description":"Name or #id"},"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}},"required":["instance","x","y","z"],"additionalProperties":false})";

constexpr std::array kTools = {
    ToolInfo{
        .name = "list_scene",
        .title = "List the scene",
        .description = "Lists the meshes and the instances with position, rotation, scale and "
                       "bounding box. At most 100 instances; 'skip' leaves out the first ones.",
        .parameters =
            R"({"type":"object","properties":{"skip":{"type":"integer","minimum":0}},"additionalProperties":false})",
        .readOnly = true},
    ToolInfo{.name = "describe_object",
             .title = "Describe an object",
             .description = "Everything about one object. Of an instance: placement, matrix, "
                            "bounding box in the scene, triangles. Of a mesh: bounding box in its "
                            "own coordinates, triangles, its instances.",
             .parameters = kObject,
             .readOnly = true},
    ToolInfo{.name = "list_models",
             .title = "List the models",
             .description = "The names of all models that add_object can load.",
             .parameters = kNothing,
             .readOnly = true},
    ToolInfo{
        .name = "add_object",
        .title = "Add an object",
        .description =
            "Shows a model once more: loads it when needed, otherwise adds an instance. The new "
            "instance has its centre at 0 0 0 and its largest side is 2 long. 'model' is a name of "
            "list_models or of a loaded mesh; 'name' is optional.",
        .parameters =
            R"({"type":"object","properties":{"model":{"type":"string"},"name":{"type":"string"}},"required":["model"],"additionalProperties":false})"},
    ToolInfo{.name = "delete_instance",
             .title = "Delete an instance",
             .description = "Deletes one instance. Its mesh stays loaded.",
             .parameters = kInstance,
             .destructive = true},
    ToolInfo{
        .name = "delete_mesh",
        .title = "Delete a mesh",
        .description = "Unloads a mesh and deletes all its instances. Only when the user wants all "
                       "of them gone.",
        .parameters =
            R"({"type":"object","properties":{"mesh":{"type":"string","description":"Name or #id"}},"required":["mesh"],"additionalProperties":false})",
        .destructive = true},
    ToolInfo{
        .name = "rename_object",
        .title = "Rename an object",
        .description = "Gives a mesh or an instance a new name, exactly as the user wrote it.",
        .parameters =
            R"({"type":"object","properties":{"object":{"type":"string","description":"Name or #id"},"name":{"type":"string"}},"required":["object","name"],"additionalProperties":false})"},
    ToolInfo{.name = "set_position",
             .title = "Set the position",
             .description = "Puts the centre of the bounding box of an unrotated instance there. "
                            "Compare with 'position', not with the box.",
             .parameters = kVector},
    ToolInfo{.name = "move",
             .title = "Move",
             .description = "Moves an instance by this distance.",
             .parameters = kVector},
    ToolInfo{.name = "set_rotation",
             .title = "Set the rotation",
             .description = "Sets the rotation in degrees around the axes of the scene, applied in "
                            "the order x, y, z.",
             .parameters = kVector},
    ToolInfo{.name = "rotate",
             .title = "Rotate further",
             .description = "Rotates an instance further around its centre, in degrees around the "
                            "axes of the scene.",
             .parameters = kVector},
    ToolInfo{.name = "set_scale",
             .title = "Set the scale",
             .description = "Sets the scale along the axes of the object; 1 is the size after "
                            "loading, a negative value mirrors.",
             .parameters = kVector},
    ToolInfo{.name = "scale_by",
             .title = "Multiply the scale",
             .description = "Multiplies the present scale: 2 2 2 is twice as big. The centre stays "
                            "where it is.",
             .parameters = kVector},
    ToolInfo{
        .name = "set_matrix",
        .title = "Set the matrix",
        .description = "Sets the matrix from the mesh's own coordinates to the scene: the first "
                       "three rows, 12 numbers row by row.",
        .parameters =
            R"({"type":"object","properties":{"instance":{"type":"string","description":"Name or #id"},"rows":{"type":"array","items":{"type":"number"},"minItems":12,"maxItems":12}},"required":["instance","rows"],"additionalProperties":false})"},
    ToolInfo{.name = "undo",
             .title = "Undo",
             .description = "Takes back what the present message has changed so far; when that is "
                            "nothing, what the message or command before it changed. The answer "
                            "names what was taken back.",
             .parameters = kNothing},
    ToolInfo{.name = kSnapshotTool,
             .title = "Take a snapshot",
             .description = "A picture of the scene as the user sees it, with the position of the "
                            "camera. Colours show the direction of the surface and are no "
                            "materials. Use it to check how something looks; for positions and "
                            "sizes the numbers are exact and faster.",
             .parameters = kNothing,
             .readOnly = true},
};

// --- Parameters ---

class Arguments {
public:
    explicit Arguments(const Value& value) : value_(&value) {}

    [[nodiscard]] std::string text(std::string_view name) {
        const Value* const found = value_->find(name);
        if (found == nullptr || found->string() == nullptr || found->string()->empty()) {
            fail(std::format("'{}' has to be a text", name));
            return {};
        }
        return *found->string();
    }
    [[nodiscard]] std::optional<std::string> optionalText(std::string_view name) {
        const Value* const found = value_->find(name);
        if (found == nullptr || found->isNull() ||
            (found->string() != nullptr && found->string()->empty())) {
            return std::nullopt;
        }
        return text(name);
    }
    [[nodiscard]] float number(std::string_view name) { return number(value_->find(name), name); }
    [[nodiscard]] glm::vec3 vector() { return {number("x"), number("y"), number("z")}; }
    [[nodiscard]] glm::mat4 matrix() {
        constexpr std::size_t kNumbers = 12;
        glm::mat4 result{1.0F};
        const Value* const rows = value_->find("rows");
        if (rows == nullptr || rows->array() == nullptr || rows->array()->size() != kNumbers) {
            fail("'rows' has to be 12 numbers");
            return result;
        }
        for (std::size_t i = 0; i < kNumbers; ++i) {
            result[static_cast<int>(i % 4)][static_cast<int>(i / 4)] =
                number(&(*rows->array())[i], "rows");
        }
        return result;
    }
    [[nodiscard]] const std::string& problem() const noexcept { return problem_; }

private:
    [[nodiscard]] float number(const Value* found, std::string_view name) {
        if (found == nullptr || found->number() == nullptr) {
            fail(std::format("'{}' has to be a number", name));
            return 0.0F;
        }
        return static_cast<float>(*found->number());
    }
    void fail(std::string problem) {
        if (problem_.empty()) {
            problem_ = std::move(problem);
        }
    }

    const Value* value_;
    std::string problem_;
};

[[nodiscard]] std::size_t skipOf(const ToolCall& call) {
    const Value* const skip = call.arguments.find("skip");
    if (skip == nullptr || skip->number() == nullptr) {
        return 0;
    }
    return static_cast<std::size_t>(std::clamp(*skip->number(), 0.0, 1.0e9));
}

// --- Results ---

[[nodiscard]] Value text(std::string_view value) {
    return Value{std::string{value}};
}
[[nodiscard]] Value count(std::size_t value) {
    return Value{static_cast<double>(value)};
}
// 0.3 and not 0.30000001192: the shortest text that means the same float.
[[nodiscard]] Value number(float value) {
    const std::string shortest = std::format("{}", value);
    double result = 0.0;
    std::from_chars(shortest.data(), shortest.data() + shortest.size(), result);
    return Value{result};
}
[[nodiscard]] Value vector(const glm::vec3& v) {
    // Five digits after the point are more than anybody needs; they hide rounding errors.
    const auto rounded = [](float x) { return number(std::round(x * 1.0e5F) / 1.0e5F); };
    return Value{Array{rounded(v.x), rounded(v.y), rounded(v.z)}};
}
[[nodiscard]] Value box(const scene::Aabb& bounds) {
    return Value{Object{{"min", vector(bounds.min)},
                        {"max", vector(bounds.max)},
                        {"size", vector(bounds.extent())}}};
}
[[nodiscard]] Value id(auto objectId) {
    return Value{static_cast<double>(objectId.value)};
}

[[nodiscard]] Object describe(const ops::MeshSummary& mesh) {
    return {{"id", id(mesh.id)}, {"name", text(mesh.name)}, {"triangles", count(mesh.triangles)}};
}

// `vertices`: how many may still be read for boxes.
[[nodiscard]] Object describe(const ops::InstanceSummary& instance, const scene::Scene& scene,
                              std::size_t& vertices) {
    Object result{{"id", id(instance.id)},
                  {"name", text(instance.name)},
                  {"position", vector(instance.transform.position)},
                  {"rotation", vector(instance.transform.rotation)},
                  {"scale", vector(instance.transform.scale)}};
    if (!instance.transformExact) {
        result.emplace_back("skew", Value{true});
    }
    const scene::SceneInstance* const found = scene.find(instance.id);
    if (found == nullptr) {
        return result;  // deleted
    }
    const scene::SceneMesh& mesh = *scene.find(found->mesh);
    result.insert(result.begin() + 2, {"mesh", text(mesh.name)});
    if (mesh.geometry->positions.size() <= vertices) {
        vertices -= mesh.geometry->positions.size();
        result.emplace_back("box", box(scene::transformedBounds(*mesh.geometry, found->placement)));
    }
    return result;
}
[[nodiscard]] Value describe(const ops::InstanceSummary& instance, const scene::Scene& scene) {
    std::size_t vertices = kMostVertices;
    return Value{describe(instance, scene, vertices)};
}

[[nodiscard]] Value names(const std::vector<ops::InstanceSummary>& instances) {
    Array result;
    for (const ops::InstanceSummary& instance : instances) {
        if (result.size() == kMostInstances) {
            result.push_back(text(std::format("and {} more", instances.size() - kMostInstances)));
            break;
        }
        result.push_back(text(instance.name));
    }
    return Value{std::move(result)};
}

[[nodiscard]] Value rows(const glm::mat4& matrix) {
    Array result;
    for (int row = 0; row < 4; ++row) {
        Array numbers;
        for (int column = 0; column < 4; ++column) {
            numbers.push_back(number(matrix[column][row]));
        }
        result.emplace_back(std::move(numbers));
    }
    return Value{std::move(result)};
}

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

std::span<const ToolInfo> sceneTools() noexcept {
    return kTools;
}

std::string_view sceneInstructions() noexcept {
    return embedded::kSceneToolsPrompt;
}

std::expected<ops::Operation, std::string> parseCall(const ToolCall& call) {
    using Mode = ops::ChangeMode;
    const std::string_view tool = call.name;
    Arguments in{call.arguments};
    ops::Operation operation;
    if (tool == "list_scene") {
        operation = ops::ListScene{};
    } else if (tool == "describe_object") {
        operation = ops::DescribeObject{.object = in.text("object")};
    } else if (tool == "list_models") {
        operation = ops::ListModels{};
    } else if (tool == "add_object") {
        operation = ops::AddObject{.model = in.text("model"), .name = in.optionalText("name")};
    } else if (tool == "delete_instance") {
        operation = ops::DeleteInstance{.instance = in.text("instance")};
    } else if (tool == "delete_mesh") {
        operation = ops::DeleteMesh{.mesh = in.text("mesh")};
    } else if (tool == "rename_object") {
        operation = ops::RenameObject{.object = in.text("object"), .name = in.text("name")};
    } else if (tool == "set_position" || tool == "move") {
        operation = ops::ChangePosition{.instance = in.text("instance"),
                                        .value = in.vector(),
                                        .mode = tool == "move" ? Mode::Change : Mode::Set};
    } else if (tool == "set_rotation" || tool == "rotate") {
        operation = ops::ChangeRotation{.instance = in.text("instance"),
                                        .degrees = in.vector(),
                                        .mode = tool == "rotate" ? Mode::Change : Mode::Set};
    } else if (tool == "set_scale" || tool == "scale_by") {
        operation = ops::ChangeScale{.instance = in.text("instance"),
                                     .factors = in.vector(),
                                     .mode = tool == "scale_by" ? Mode::Change : Mode::Set};
    } else if (tool == "set_matrix") {
        operation = ops::SetMatrix{.instance = in.text("instance"), .matrix = in.matrix()};
    } else if (tool == "undo") {
        operation = ops::Undo{};
    } else {
        return std::unexpected(std::format("There is no tool '{}'", tool));
    }
    if (!in.problem().empty()) {
        return std::unexpected(in.problem());
    }
    return operation;
}

std::string describeScene(const scene::Scene& scene, std::size_t skip) {
    Array meshes;
    for (const scene::SceneMesh& mesh : scene.meshes()) {
        meshes.emplace_back(describe(ops::summarize(mesh)));
    }
    const auto all = scene.instances();
    const std::size_t first = std::min(skip, all.size());
    const std::size_t end = std::min(first + kMostInstances, all.size());
    std::size_t vertices = kMostVertices;
    Array instances;
    for (std::size_t i = first; i < end; ++i) {
        instances.emplace_back(describe(ops::summarize(all[i]), scene, vertices));
    }
    Object result{{"meshes", Value{std::move(meshes)}}, {"instances", Value{std::move(instances)}}};
    if (end < all.size()) {
        result.emplace_back("more_instances", count(all.size() - end));
    }
    return json::format(Value{std::move(result)});
}

std::string describeOutcome(const ops::Outcome& outcome, const scene::Scene& scene) {
    return std::visit(
        Overloaded{
            [&](const ops::SceneList&) { return describeScene(scene); },
            [&](const ops::MeshDescription& mesh) {
                Object result = describe(mesh.summary);
                result.emplace_back("kind", text("mesh"));
                result.emplace_back("vertices", count(mesh.vertices));
                result.emplace_back("box_in_own_coordinates", box(mesh.bounds));
                result.emplace_back("instances", names(mesh.instances));
                return json::format(Value{std::move(result)});
            },
            [&](const ops::InstanceDescription& instance) {
                std::size_t none = 0;  // the box is known already
                Object result = describe(instance.summary, scene, none);
                result.emplace_back("kind", text("instance"));
                result.emplace_back("triangles", count(instance.mesh.triangles));
                result.emplace_back("box", box(instance.bounds));
                result.emplace_back("matrix_rows", rows(instance.matrix));
                return json::format(Value{std::move(result)});
            },
            [](const ops::ModelList& list) {
                Array models;
                for (const scene::ModelEntry& model : list.models) {
                    models.push_back(text(model.name));
                }
                return json::format(Value{Object{{"models", Value{std::move(models)}}}});
            },
            [&](const ops::MeshAdded& added) {
                return json::format(Value{Object{{"loaded_mesh", Value{describe(added.mesh)}},
                                                 {"added", describe(added.instance, scene)},
                                                 {"at_the_same_place", names(added.samePlace)}}});
            },
            [](const ops::MeshAlreadyLoaded& loaded) {
                return json::format(
                    Value{Object{{"already_loaded", Value{describe(loaded.mesh)}}}});
            },
            [&](const ops::InstanceAdded& added) {
                return json::format(Value{Object{{"added", describe(added.instance, scene)},
                                                 {"at_the_same_place", names(added.samePlace)}}});
            },
            [](const ops::InstanceDeleted& deleted) {
                return json::format(
                    Value{Object{{"deleted_instance", text(deleted.instance.name)},
                                 {"mesh", text(deleted.mesh.name)},
                                 {"instances_left", count(deleted.instancesLeft)}}});
            },
            [](const ops::MeshDeleted& deleted) {
                return json::format(Value{Object{{"deleted_mesh", text(deleted.mesh.name)},
                                                 {"deleted_instances", count(deleted.instances)}}});
            },
            [](const ops::ObjectRenamed& renamed) {
                return json::format(Value{
                    Object{{"name", text(renamed.name)}, {"old_name", text(renamed.oldName)}}});
            },
            [&](const ops::InstancePlaced& placed) {
                Object result{{"changed", describe(placed.instance, scene)}};
                if (placed.skewRemoved) {
                    result.emplace_back("skew_removed", Value{true});
                }
                return json::format(Value{std::move(result)});
            },
            [](const ops::ChangeUndone& undone) {
                return json::format(Value{Object{{"undone", text(undone.what)},
                                                 {"changes", count(undone.changes)},
                                                 {"undo_steps_left", count(undone.stepsLeft)}}});
            },
        },
        outcome);
}

void SceneTools::run(std::shared_ptr<Call> call, scene::UndoGroup group, Done done) {
    if (call->tool().name == kSnapshotTool) {
        snapshots_.push_back({.call = std::move(call), .done = std::move(done)});
        return;
    }
    auto operation = parseCall(call->tool());
    if (!operation) {
        call->answer({.text = std::move(operation.error()), .png = {}, .error = true});
        done(nullptr);
        return;
    }
    if (!call->begin()) {
        done(nullptr);
        return;
    }
    operations_->submitBatch(
        {std::move(*operation)}, group,
        [this, call = std::move(call),
         done = std::move(done)](const std::vector<ops::Step>& steps) {
            const ops::Step& step = steps.front();
            if (!step.result) {
                call->answer({.text = step.result.error().message, .png = {}, .error = true});
            } else if (std::holds_alternative<ops::ListScene>(step.operation)) {
                call->answer(
                    {.text = describeScene(operations_->scene(), skipOf(call->tool())), .png = {}});
            } else {
                call->answer(
                    {.text = describeOutcome(*step.result, operations_->scene()), .png = {}});
            }
            done(&step);
        });
}

void SceneTools::update() {
    while (!snapshots_.empty() && operations_->idle()) {
        const Waiting next = std::move(snapshots_.front());
        snapshots_.pop_front();
        if (next.call->begin()) {
            auto snapshot = takeSnapshot_();
            next.call->answer(
                snapshot ? std::move(*snapshot)
                         : ToolResult{.text = snapshot.error().message, .png = {}, .error = true});
        }
        next.done(nullptr);
    }
}

}  // namespace rtx::mcp
