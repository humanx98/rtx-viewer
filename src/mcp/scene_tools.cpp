#include "mcp/scene_tools.hpp"

#include "core/path_text.hpp"
#include "scene/names.hpp"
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
constexpr std::string_view kPoint =
    R"({"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}},"required":["x","y","z"],"additionalProperties":false})";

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
    ToolInfo{
        .name = "set_visible",
        .title = "Hide or show",
        .description = "Takes an instance out of the picture without deleting it, or brings "
                       "it back.",
        .parameters =
            R"({"type":"object","properties":{"instance":{"type":"string","description":"Name or #id"},"visible":{"type":"boolean"}},"required":["instance","visible"],"additionalProperties":false})"},
    ToolInfo{.name = "clear_scene",
             .title = "Clear the scene",
             .description = "Deletes all meshes and all instances; camera and settings stay. Only "
                            "when the user wants everything gone.",
             .parameters = kNothing,
             .destructive = true},
    ToolInfo{.name = "get_camera",
             .title = "Where the camera is",
             .description = "Position, target, distance and angles. angle_around: 0 is a view from "
                            "the front (+z), 90 from the right (+x); angle_up: above the target.",
             .parameters = kNothing,
             .readOnly = true},
    ToolInfo{.name = "place_camera",
             .title = "Put the camera at a point",
             .description = "Puts the camera there; it looks at the same target as before.",
             .parameters = kPoint},
    ToolInfo{.name = "look_at",
             .title = "Look at a point",
             .description = "Turns the camera to this point; the camera stays where it is.",
             .parameters = kPoint},
    ToolInfo{
        .name = "orbit_camera",
        .title = "Move the camera around its target",
        .description = "In degrees: 'right' moves the camera to its right, so that more of the "
                       "right side is seen; 'up' moves it higher. Negative: left, down.",
        .parameters =
            R"({"type":"object","properties":{"right":{"type":"number"},"up":{"type":"number"}},"additionalProperties":false})"},
    ToolInfo{
        .name = "change_distance",
        .title = "Camera closer or farther",
        .description = "Divides (closer) or multiplies (farther) the distance to the target by "
                       "'factor', which is at least 1; 1.5 when it is left out.",
        .parameters =
            R"({"type":"object","properties":{"direction":{"type":"string","enum":["closer","farther"]},"factor":{"type":"number","minimum":1}},"required":["direction"],"additionalProperties":false})"},
    ToolInfo{
        .name = "view_from",
        .title = "View from a side",
        .description = "Looks at the present target from this side of the scene, from the same "
                       "distance.",
        .parameters =
            R"({"type":"object","properties":{"side":{"type":"string","enum":["front","back","left","right","top","bottom"]}},"required":["side"],"additionalProperties":false})"},
    ToolInfo{.name = "frame_object",
             .title = "Show all of an object",
             .description = "Moves the camera so that a mesh with all its instances, or one "
                            "instance, is fully visible, from the same direction. To see it from "
                            "a side, use view_from first.",
             .parameters = kObject},
    ToolInfo{.name = "reset_camera",
             .title = "Reset the camera",
             .description = "The view that the viewer starts with.",
             .parameters = kNothing},
    ToolInfo{.name = "get_settings",
             .title = "List the settings",
             .description = "All settings with their value, the possible values and why something "
                            "is not possible, and the frame rate.",
             .parameters = kNothing,
             .readOnly = true},
    ToolInfo{
        .name = "change_setting",
        .title = "Change a setting",
        .description = "pause (rendering stops, the last picture stays), vsync, shared-buffer and "
                       "shared-semaphore are on or off; frames-in-flight is 1 or 2; backend is "
                       "vulkan-rt, vulkan-rq or hiprt; gpu (of the renderer) and viewport-gpu take "
                       "a part of the name, or discrete or integrated.",
        .parameters =
            R"({"type":"object","properties":{"setting":{"type":"string","enum":["pause","vsync","backend","gpu","viewport-gpu","shared-buffer","shared-semaphore","frames-in-flight"]},"value":{"type":"string"}},"required":["setting","value"],"additionalProperties":false})"},
    ToolInfo{
        .name = "save_snapshot",
        .title = "Save a snapshot",
        .description = "Saves the picture of the viewport as a PNG file for the user, in the "
                       "folder of the viewer for snapshots. 'name' is a file name without folder; "
                       "without it the file gets date and time. Never replaces a file. Only when "
                       "the user wants a file; to look at the scene use take_snapshot.",
        .parameters =
            R"({"type":"object","properties":{"name":{"type":"string"}},"additionalProperties":false})"},
    ToolInfo{
        .name = kListTool,
        .title = "Run a list",
        .description =
            "Carries out many operations and questions in one call, in their order, all at once "
            "or, when one fails, none. Each entry is the name of a tool and its values in the "
            "order of its parameters: "
            "[[\"add_object\",\"cube\"],[\"set_position\",\"cube\",-3,0,1],"
            "[\"describe_object\",\"lucy_1\"]]. After add_object, the name of its mesh means the "
            "new "
            "instance, so no names are needed to place it. An answer shows things as they are at "
            "its entry, but arrives only at the end: ask in one list and change in the next when "
            "you need numbers first. At most 1000 entries. Not possible in a list: undo, "
            "take_snapshot, save_snapshot, run_list, and changing backend, gpu or viewport-gpu.",
        .parameters =
            R"({"type":"object","properties":{"entries":{"type":"array","minItems":1,"maxItems":1000,"items":{"type":"array","minItems":1,"items":{"type":["string","number","boolean"]}}}},"required":["entries"],"additionalProperties":false})"},
    ToolInfo{.name = "undo",
             .title = "Undo",
             .description = "Takes back what the present message has changed so far; when that is "
                            "nothing, the last change before it, whatever it was: the scene, the "
                            "camera (also by mouse) or a setting. The answer names what was taken "
                            "back.",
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
    [[nodiscard]] float optionalNumber(std::string_view name, float otherwise) {
        const Value* const found = value_->find(name);
        return found == nullptr || found->isNull() ? otherwise : number(found, name);
    }
    [[nodiscard]] bool flag(std::string_view name) {
        const Value* const found = value_->find(name);
        if (found == nullptr || found->boolean() == nullptr) {
            fail(std::format("'{}' has to be true or false", name));
            return false;
        }
        return *found->boolean();
    }
    // The position of the text in `values`.
    [[nodiscard]] std::size_t oneOf(std::string_view name,
                                    std::span<const std::string_view> values) {
        const std::string value = text(name);
        const auto found = std::ranges::find(values, value);
        if (found == values.end()) {
            fail(std::format("'{}' cannot be '{}'", name, value));
            return 0;
        }
        return static_cast<std::size_t>(found - values.begin());
    }
    [[nodiscard]] ops::Setting setting() {
        const std::string name = text("setting");
        const auto setting = ops::parseSetting(name);
        if (!setting) {
            fail(std::format("There is no setting '{}'", name));
        }
        return setting.value_or(ops::Setting::Pause);
    }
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

[[nodiscard]] Value describe(const ops::SettingInfo& setting) {
    Array possible;
    Object notPossible;
    for (const ops::SettingChoice& choice : setting.choices) {
        if (choice.reason.empty()) {
            possible.push_back(text(choice.value));
        } else {
            notPossible.emplace_back(choice.value, text(choice.reason));
        }
    }
    Object result{{"setting", text(ops::settingName(setting.setting))},
                  {"value", text(setting.value)}};
    if (!setting.reason.empty()) {
        result.emplace_back("why", text(setting.reason));
    }
    result.emplace_back("possible", Value{std::move(possible)});
    if (!notPossible.empty()) {
        result.emplace_back("not_possible", Value{std::move(notPossible)});
    }
    return Value{std::move(result)};
}

[[nodiscard]] Object describe(const ops::CameraDescription& camera) {
    return {{"position", vector(camera.position)},
            {"target", vector(camera.target)},
            {"distance", number(camera.distance)},
            {"angle_around", number(camera.yaw)},
            {"angle_up", number(camera.pitch)}};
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
    if (!instance.visible) {
        result.emplace_back("hidden", Value{true});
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

[[nodiscard]] std::optional<ops::Operation> parseCameraCall(std::string_view tool, Arguments& in) {
    if (tool == "get_camera") {
        return ops::DescribeCamera{};
    }
    if (tool == "place_camera") {
        return ops::PlaceCamera{.position = in.vector()};
    }
    if (tool == "look_at") {
        return ops::LookAt{.point = in.vector()};
    }
    if (tool == "orbit_camera") {
        const float right = in.optionalNumber("right", 0.0F);
        return ops::Orbit{.right = right, .up = in.optionalNumber("up", 0.0F)};
    }
    if (tool == "change_distance") {
        constexpr std::array<std::string_view, 2> kDirections = {"closer", "farther"};
        const bool closer = in.oneOf("direction", kDirections) == 0;
        return ops::ChangeDistance{
            .closer = closer,
            .factor = in.optionalNumber("factor", ops::ChangeDistance::kDefaultFactor)};
    }
    if (tool == "view_from") {
        constexpr std::array<std::string_view, 6> kSides = {"front", "back", "left",
                                                            "right", "top",  "bottom"};
        return ops::ViewFrom{.view = static_cast<scene::FixedView>(in.oneOf("side", kSides))};
    }
    if (tool == "frame_object") {
        return ops::FrameObject{.object = in.text("object")};
    }
    if (tool == "reset_camera") {
        return ops::ResetCamera{};
    }
    return std::nullopt;
}

// --- Lists ---

constexpr std::size_t kLongestAnswers = 50'000;  // characters; Claude Code cuts longer results
constexpr std::size_t kMostNotes = 20;
constexpr std::string_view kMayOnlyLook =
    "This session may look at the scene but not change it. The user can allow it with 'May change "
    "this scene' in the Assistant panel of the viewer. Nothing was done.";

// The answer to a list, built while it runs.
class ListAnswer {
public:
    // Entries before it, when the list began again, are forgotten.
    void add(std::size_t entry, std::string_view tool, std::size_t skip, const ops::Step& step,
             const scene::Scene& scene) {
        if (entry == 0) {
            *this = {};
        }
        ++entries_;
        const ops::Outcome& outcome = *step.result;
        if (!ops::onlyReads(step.operation)) {
            addChange(entry, tool, step.operation, outcome);
            return;
        }
        // After the first one that is too long all are left out, so that the rest can be asked for
        // in one piece.
        if (leftOut_.empty()) {
            const std::string answer = std::holds_alternative<ops::ListScene>(step.operation)
                                           ? describeScene(scene, skip)
                                           : describeOutcome(outcome, scene);
            if (answers_.size() + answer.size() <= kLongestAnswers) {
                answers_ += std::format(R"({}{{"entry":{},"answer":{}}})",
                                        answers_.empty() ? "" : ",", entry + 1, answer);
                return;
            }
        }
        leftOut_.push_back(count(entry + 1));
    }

    [[nodiscard]] std::string text() const {
        Object result{{"entries", count(entries_)}};
        if (!done_.empty()) {
            Object done;
            for (const auto& [tool, times] : done_) {
                done.emplace_back(tool, count(times));
            }
            result.emplace_back("done", Value{std::move(done)});
        }
        if (!chosen_.empty()) {
            Object chosen;
            for (const auto& [mesh, instances] : chosen_) {
                chosen.emplace_back(mesh, joined(instances));
            }
            result.emplace_back("names_chosen", Value{std::move(chosen)});
        }
        if (!notes_.empty()) {
            result.emplace_back("notes", Value{notes_});
        }
        if (!leftOut_.empty()) {
            result.emplace_back("answers_left_out", Value{leftOut_});
        }
        std::string text = json::format(Value{std::move(result)});
        if (!answers_.empty()) {
            text.pop_back();
            text += R"(,"answers":[)" + answers_ + "]}";
        }
        return text;
    }

private:
    void addChange(std::size_t entry, std::string_view tool, const ops::Operation& operation,
                   const ops::Outcome& outcome) {
        const auto done =
            std::ranges::find(done_, tool, &std::pair<std::string, std::size_t>::first);
        if (done == done_.end()) {
            done_.emplace_back(tool, 1);
        } else {
            ++done->second;
        }
        if (const auto* mesh = std::get_if<ops::MeshAdded>(&outcome); mesh != nullptr) {
            choose(mesh->mesh.name, mesh->instance.name);
        } else if (const auto* added = std::get_if<ops::InstanceAdded>(&outcome);
                   added != nullptr) {
            if (const auto& add = std::get<ops::AddInstance>(operation); !add.name) {
                choose(add.mesh, added->instance.name);
            }
        }
        if (!ops::isChange(outcome)) {
            note(entry, "nothing to change, it was so already");
        }
        if (const auto* placed = std::get_if<ops::InstancePlaced>(&outcome);
            placed != nullptr && placed->skewRemoved) {
            note(entry, "the skew of the matrix was removed");
        }
        if (const auto* setting = std::get_if<ops::SettingChanged>(&outcome); setting != nullptr) {
            for (const ops::SettingInfo& other : setting->consequences) {
                note(entry, std::format("because of it, {} is now {}",
                                        ops::settingName(other.setting), other.value));
            }
        }
        if (const auto* moved = std::get_if<ops::CameraMoved>(&outcome); moved != nullptr) {
            if (moved->pitchLimited) {
                note(entry, "89 degrees up or down is the limit");
            }
            if (moved->targetMoved) {
                note(entry, "the camera was put at its target and looks in the same direction");
            }
            if (moved->hidden) {
                note(entry, std::format("{} is hidden", *moved->hidden));
            }
        }
    }
    void choose(const std::string& mesh, const std::string& instance) {
        auto found = std::ranges::find(chosen_, mesh,
                                       &std::pair<std::string, std::vector<std::string>>::first);
        if (found == chosen_.end()) {
            found = chosen_.insert(chosen_.end(), {mesh, {}});
        }
        found->second.push_back(instance);
    }
    void note(std::size_t entry, std::string_view what) {
        if (notes_.size() < kMostNotes) {
            notes_.push_back(mcp::text(std::format("entry {}: {}", entry + 1, what)));
        } else if (notes_.size() == kMostNotes) {
            notes_.push_back(mcp::text("and more"));
        }
    }
    // "cube_2", "cube_3", "cube_4" as "cube_2 to cube_4".
    [[nodiscard]] static Value joined(const std::vector<std::string>& names) {
        const auto number = [](std::string_view name) {
            return scene::parseNumber(name.substr(name.rfind('_') + 1));
        };
        const auto follows = [&](std::string_view a, std::string_view b) {
            const auto first = number(a);
            const auto second = number(b);
            return first && second && *second == *first + 1 &&
                   a.substr(0, a.rfind('_')) == b.substr(0, b.rfind('_'));
        };
        Array result;
        for (std::size_t i = 0; i < names.size();) {
            std::size_t last = i;
            while (last + 1 < names.size() && follows(names[last], names[last + 1])) {
                ++last;
            }
            result.push_back(
                mcp::text(last == i ? names[i] : std::format("{} to {}", names[i], names[last])));
            i = last + 1;
        }
        return Value{std::move(result)};
    }

    std::size_t entries_{0};
    std::vector<std::pair<std::string, std::size_t>> done_;                 // by tool
    std::vector<std::pair<std::string, std::vector<std::string>>> chosen_;  // by mesh
    Array notes_;
    std::string answers_;
    Array leftOut_;
};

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
    } else if (tool == "clear_scene") {
        operation = ops::ClearScene{};
    } else if (tool == "set_visible") {
        operation = ops::SetVisible{.instance = in.text("instance"), .visible = in.flag("visible")};
    } else if (tool == "get_settings") {
        operation = ops::DescribeSettings{};
    } else if (tool == "change_setting") {
        operation = ops::ChangeSetting{.setting = in.setting(), .value = in.text("value")};
    } else if (tool == "save_snapshot") {
        operation = ops::SaveSnapshot{.name = in.optionalText("name")};
    } else if (auto camera = parseCameraCall(tool, in); camera) {
        operation = std::move(*camera);
    } else {
        return std::unexpected(std::format("There is no tool '{}'", tool));
    }
    if (!in.problem().empty()) {
        return std::unexpected(in.problem());
    }
    return operation;
}

std::expected<ToolCall, std::string> parseEntry(const Value& entry) {
    const Array* const values = entry.array();
    if (values == nullptr || values->empty() || values->front().string() == nullptr) {
        return std::unexpected(
            R"(an entry is a list that begins with the name of a tool: ["move","lucy_1",0,1,0])");
    }
    const std::string& name = *values->front().string();
    const std::span<const ToolInfo> all = sceneTools();
    const auto tool = std::ranges::find(all, name, &ToolInfo::name);
    if (tool == all.end()) {
        return std::unexpected(std::format("There is no tool '{}'", name));
    }
    if (name == kSnapshotTool || name == kListTool) {
        return std::unexpected(std::format("{} cannot be in a list; call it on its own", name));
    }
    const auto schema = json::parse(tool->parameters);
    const Value* const properties = schema ? schema->find("properties") : nullptr;
    Object arguments;
    std::string expected;
    std::size_t next = 1;
    if (properties != nullptr && properties->object() != nullptr) {
        for (const auto& [parameter, description] : *properties->object()) {
            expected += (expected.empty() ? "" : ", ") + parameter;
            if (next >= values->size()) {
                continue;
            }
            const Value* const type = description.find("type");
            if (type != nullptr && type->string() != nullptr && *type->string() == "array") {
                const auto rest = values->begin() + static_cast<std::ptrdiff_t>(next);
                arguments.emplace_back(parameter, Value{Array(rest, values->end())});
                next = values->size();
            } else {
                arguments.emplace_back(parameter, (*values)[next++]);
            }
        }
    }
    if (next < values->size()) {
        return std::unexpected(expected.empty()
                                   ? std::format("{} takes no values", name)
                                   : std::format("too many values; {} takes: {}", name, expected));
    }
    return ToolCall{.name = name, .arguments = Value{std::move(arguments)}};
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
            [](const ops::SettingsDescription& description) {
                Array settings;
                for (const ops::SettingInfo& setting : description.settings) {
                    settings.push_back(describe(setting));
                }
                Object result{{"settings", Value{std::move(settings)}}};
                if (description.stats.valid) {
                    result.emplace_back(
                        "fps", number(static_cast<float>(std::round(description.stats.fps))));
                    result.emplace_back("gpu_trace_ms",
                                        number(static_cast<float>(description.stats.avgGpuMs)));
                }
                return json::format(Value{std::move(result)});
            },
            [](const ops::CameraDescription& camera) {
                return json::format(Value{Object{{"camera", Value{describe(camera)}}}});
            },
            [](const ops::SceneCleared& cleared) {
                return json::format(Value{Object{{"deleted_meshes", count(cleared.meshes)},
                                                 {"deleted_instances", count(cleared.instances)}}});
            },
            [](const ops::VisibilitySet& set) {
                return json::format(Value{Object{{"instance", text(set.instance.name)},
                                                 {"visible", Value{set.instance.visible}},
                                                 {"changed", Value{set.changed}}}});
            },
            [](const ops::SettingChanged& changed) {
                Object result{{"now", describe(changed.setting)},
                              {"before", text(changed.before)},
                              {"changed", Value{changed.changed}}};
                Array others;
                for (const ops::SettingInfo& other : changed.consequences) {
                    others.push_back(describe(other));
                }
                if (!others.empty()) {
                    result.emplace_back("also_different_now", Value{std::move(others)});
                }
                return json::format(Value{std::move(result)});
            },
            [](const ops::CameraMoved& moved) {
                Object result{{"camera", Value{describe(moved.camera)}},
                              {"changed", Value{moved.changed}}};
                if (moved.pitchLimited) {
                    result.emplace_back("note", text("89 degrees up or down is the limit"));
                }
                if (moved.targetMoved) {
                    result.emplace_back("note", text("The camera was put at its target, so it "
                                                     "looks in the same direction as before"));
                }
                if (moved.hidden) {
                    result.emplace_back("hidden", text(*moved.hidden));
                }
                return json::format(Value{std::move(result)});
            },
            [](const ops::SnapshotSaved& saved) {
                return json::format(Value{Object{{"saved", text(core::utf8(saved.path))},
                                                 {"width", count(saved.width)},
                                                 {"height", count(saved.height)}}});
            },
            [](const ops::ChangeUndone& undone) {
                Object result{{"undone", text(undone.what)},
                              {"changes", count(undone.changes)},
                              {"undo_steps_left", count(undone.stepsLeft)}};
                Array problems;
                for (const std::string& problem : undone.problems) {
                    problems.push_back(text(problem));
                }
                if (!problems.empty()) {
                    result.emplace_back("not_undone", Value{std::move(problems)});
                }
                return json::format(Value{std::move(result)});
            },
        },
        outcome);
}

void SceneTools::run(std::shared_ptr<Call> call, scene::UndoGroup group, Access access, Done done) {
    if (call->tool().name == kListTool) {
        runList(std::move(call), group, access, std::move(done));
        return;
    }
    if (call->tool().name == kSnapshotTool) {
        snapshots_.push_back({.call = std::move(call), .done = std::move(done)});
        return;
    }
    auto operation = parseCall(call->tool());
    if (!operation) {
        call->answer({.text = std::move(operation.error()), .png = {}, .error = true});
        done({});
        return;
    }
    if (access == Access::Read && !ops::onlyReads(*operation)) {
        call->answer({.text = std::string{kMayOnlyLook}, .png = {}, .error = true});
        done({});
        return;
    }
    if (!call->begin()) {
        done({});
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
            done({.steps = steps, .list = false, .problem = {}});
        });
}

void SceneTools::runList(std::shared_ptr<Call> call, scene::UndoGroup group, Access access,
                         Done done) {
    const auto refuse = [&](std::string why) {
        call->answer({.text = std::move(why), .png = {}, .error = true});
        done({});
    };
    const Value* const entries = call->tool().arguments.find("entries");
    if (entries == nullptr || entries->array() == nullptr || entries->array()->empty()) {
        refuse("'entries' has to be a list with at least one entry. Nothing was done.");
        return;
    }
    const auto failed = [](std::size_t entry, std::string_view tool, std::string_view why) {
        return std::format("Entry {}{} failed: {}{} Nothing of the list was done.", entry + 1,
                           tool.empty() ? "" : std::format(" ({})", tool), why,
                           why.ends_with('.') ? "" : ".");
    };
    struct Entry {
        std::string tool;
        std::size_t skip{0};
    };
    std::vector<Entry> known;
    std::vector<ops::Operation> operations;
    for (const Value& entry : *entries->array()) {
        const std::size_t number = known.size();
        auto single = parseEntry(entry);
        if (!single) {
            refuse(failed(number, {}, single.error()));
            return;
        }
        auto operation = parseCall(*single);
        if (!operation) {
            refuse(failed(number, single->name, operation.error()));
            return;
        }
        if (access == Access::Read && !ops::onlyReads(*operation)) {
            refuse(std::format("Entry {} ({}) would change something. {}", number + 1, single->name,
                               kMayOnlyLook));
            return;
        }
        operations.push_back(std::move(*operation));
        known.push_back({.tool = single->name, .skip = skipOf(*single)});
    }
    if (!call->begin()) {
        done({});
        return;
    }
    const auto answer = std::make_shared<ListAnswer>();
    const auto tools = std::make_shared<const std::vector<Entry>>(std::move(known));
    operations_->submitList(
        std::move(operations), group,
        [this, answer, tools](std::size_t entry, const ops::Step& step) {
            answer->add(entry, (*tools)[entry].tool, (*tools)[entry].skip, step,
                        operations_->scene());
        },
        [call = std::move(call), done = std::move(done), answer, tools,
         failed](const ops::ListResult& result) {
            if (!result.failure) {
                call->answer({.text = answer->text(), .png = {}});
                done({.steps = result.steps, .list = true, .problem = {}});
                return;
            }
            const auto& [entry, error] = *result.failure;
            call->answer(
                {.text = entry ? failed(*entry, (*tools)[*entry].tool, error.message)
                               : std::format("{} Nothing of the list was done.", error.message),
                 .png = {},
                 .error = true});
            done({.steps = result.steps, .list = true, .problem = error.message});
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
        next.done({});
    }
}

}  // namespace rtx::mcp
