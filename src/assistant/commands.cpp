#include "assistant/commands.hpp"

#include "scene/names.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace rtx::assistant {

namespace {

using operations::ChangeMode;
using Arguments = std::span<const std::string>;
using Parsed = std::expected<Command, std::string>;

constexpr std::string_view kSpace = " \t\r\n\v\f";

constexpr std::array kCommands = {
    CommandInfo{.name = "help",
                .arguments = "[command]",
                .summary = "List the commands, or explain one",
                .details = {}},
    CommandInfo{.name = "list",
                .arguments = "",
                .summary = "List the meshes and their instances",
                .details = {}},
    CommandInfo{
        .name = "info",
        .arguments = "<object>",
        .summary = "Everything about a mesh or an instance",
        .details =
            "A mesh: its file, triangles, bounding box and instances. An instance: its mesh, "
            "position, rotation, scale, matrix, bounding box in the scene, size and triangles."},
    CommandInfo{
        .name = "bounds",
        .arguments = "<object>",
        .summary = "Bounding box and size",
        .details =
            "Of an instance in the scene; of a mesh in its own coordinates, as in the file."},
    CommandInfo{.name = "matrix",
                .arguments = "<instance> [16 numbers]",
                .summary = "Show the matrix, or set it",
                .details = "The numbers are given row by row; 12 numbers leave out the last row 0 "
                           "0 0 1. The matrix leads from the mesh's own coordinates to the scene."},
    CommandInfo{.name = "position",
                .arguments = "<instance> <x> <y> <z>",
                .summary = "Put the centre of the instance there",
                .details = "Y is up. A new instance is at 0 0 0."},
    CommandInfo{.name = "move",
                .arguments = "<instance> <x> <y> <z>",
                .summary = "Move the instance by this distance",
                .details = {}},
    CommandInfo{.name = "rotation",
                .arguments = "<instance> <x> <y> <z>",
                .summary = "Set the rotation in degrees",
                .details = "Angles around the axes of the scene, applied in the order X, Y, Z. The "
                           "instance turns around its centre."},
    CommandInfo{.name = "rotate",
                .arguments = "<instance> <x> <y> <z>",
                .summary = "Rotate the instance further, in degrees",
                .details = "Angles around the axes of the scene, applied in the order X, Y, Z "
                           "after the present rotation."},
    CommandInfo{.name = "scale",
                .arguments = "<instance> <factor> | <x> <y> <z>",
                .summary = "Set the scale; 1 is the size after loading",
                .details = "After loading, the largest side is 2 units long. A negative value "
                           "mirrors the instance."},
    CommandInfo{.name = "resize",
                .arguments = "<instance> <factor> | <x> <y> <z>",
                .summary = "Multiply the present scale",
                .details = {}},
    CommandInfo{.name = "models",
                .arguments = "",
                .summary = "List the models that can be loaded",
                .details = {}},
    CommandInfo{.name = "add",
                .arguments = "mesh <model> [name] | instance <mesh> [name]",
                .summary = "Load a model, or add another instance of a loaded mesh",
                .details =
                    "'/add mesh lucy' loads the model and shows it as lucy_1. '/add instance lucy' "
                    "shows it once more, as lucy_2, without loading it again. A model is an OBJ "
                    "file in the assets folder, written without its extension, or a sample."},
    CommandInfo{.name = "rename",
                .arguments = "<object> <name>",
                .summary = "Rename a mesh or an instance",
                .details = "The instances of a mesh keep their names."},
    CommandInfo{.name = "delete",
                .arguments = "instance <instance> | mesh <mesh>",
                .summary = "Delete one instance, or a mesh with all its instances",
                .details = "A mesh stays loaded when its last instance is deleted. Deleting the "
                           "mesh frees its memory."},
    CommandInfo{.name = "clear",
                .arguments = "",
                .summary = "Delete all meshes and instances",
                .details = "Camera and settings stay. One /undo brings everything back."},
    CommandInfo{.name = "hide",
                .arguments = "<instance>",
                .summary = "Take an instance out of the picture without deleting it",
                .details = {}},
    CommandInfo{.name = "show",
                .arguments = "<instance>",
                .summary = "Bring a hidden instance back",
                .details = {}},
    CommandInfo{
        .name = "camera",
        .arguments = "[position <x> <y> <z> | look <x> <y> <z> | orbit <right> [up] | closer "
                     "[factor] | farther [factor] | front | back | left | right | top | bottom | "
                     "frame <object> | reset]",
        .summary = "Show where the camera is, or move it",
        .details =
            "The camera looks at a target. 'position' puts it at a point and 'look' turns it to "
            "one. 'orbit' moves it around the target, in degrees to its right and up; negative: "
            "left and down. 'closer 2' halves the distance; without a number it changes 1.5 "
            "times. 'front' and the like look at the target from this side: front is +Z, right is "
            "+X, top is +Y. 'frame' shows all of an object from the present direction."},
    CommandInfo{.name = "settings",
                .arguments = "",
                .summary = "All settings with their possible values, and the frame rate",
                .details = {}},
    CommandInfo{.name = "set",
                .arguments = "<setting> <value>",
                .summary = "Change a setting",
                .details =
                    "Settings: pause, vsync, shared-buffer and shared-semaphore are on or off; "
                    "frames-in-flight is 1 or 2; backend is vulkan-rt, vulkan-rq or hiprt; gpu and "
                    "viewport-gpu take a part of the name, or discrete or integrated."},
    CommandInfo{.name = "pause",
                .arguments = "",
                .summary = "Pause rendering; the last picture stays",
                .details = {}},
    CommandInfo{.name = "resume", .arguments = "", .summary = "Continue rendering", .details = {}},
    CommandInfo{.name = "snapshot",
                .arguments = "[name]",
                .summary = "Save the picture of the Viewport as PNG",
                .details = "In the folder snapshots of the project. Without a name it gets date "
                           "and time. An existing file is never replaced. /undo does not delete "
                           "it."},
    CommandInfo{.name = "undo",
                .arguments = "",
                .summary = "Take the last change back: scene, camera or setting",
                .details = "One message is one step, and so are movements of the camera by hand "
                           "with nothing between them. A deleted mesh is read from its file "
                           "again."},
};

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

[[nodiscard]] std::expected<std::vector<std::string>, std::string> split(std::string_view text) {
    std::vector<std::string> words;
    while (true) {
        const std::size_t start = text.find_first_not_of(kSpace);
        if (start == std::string_view::npos) {
            return words;
        }
        text.remove_prefix(start);
        if (text.starts_with('"')) {
            const std::size_t end = text.find('"', 1);
            if (end == std::string_view::npos) {
                return std::unexpected("A closing double quote is missing.");
            }
            words.emplace_back(text.substr(1, end - 1));
            text.remove_prefix(end + 1);
        } else {
            const std::size_t end = std::min(text.find_first_of(kSpace), text.size());
            words.emplace_back(text.substr(0, end));
            text.remove_prefix(end);
        }
    }
}

// As it has to be written in a command.
[[nodiscard]] std::string usage(const CommandInfo& command) {
    return std::format("Usage: /{}{}{}", command.name, command.arguments.empty() ? "" : " ",
                       command.arguments);
}

[[nodiscard]] std::unexpected<std::string> wrongUse(const CommandInfo& command,
                                                    std::string_view problem) {
    return std::unexpected(std::format("{}\n{}", problem, usage(command)));
}

[[nodiscard]] std::expected<float, std::string> parseFloat(const std::string& word) {
    std::string_view text = word;
    if (text.starts_with('+')) {
        text.remove_prefix(1);
    }
    float value = 0.0F;
    const char* const end = std::to_address(text.end());
    const auto [rest, error] = std::from_chars(std::to_address(text.begin()), end, value);
    if (error == std::errc::result_out_of_range) {
        return std::unexpected(std::format("The number {} is out of range.", word));
    }
    if (error == std::errc{} && rest == end && std::isfinite(value)) {
        return value;
    }
    if (word.contains(',')) {
        return std::unexpected(std::format(
            "'{}' is not a number: use a point for decimals and spaces between numbers.", word));
    }
    return std::unexpected(std::format("'{}' is not a number.", word));
}

[[nodiscard]] std::expected<std::vector<float>, std::string> parseFloats(Arguments words) {
    std::vector<float> values;
    values.reserve(words.size());
    for (const std::string& word : words) {
        const auto value = parseFloat(word);
        if (!value) {
            return std::unexpected(value.error());
        }
        values.push_back(*value);
    }
    return values;
}

[[nodiscard]] Command sceneCommand(operations::Operation operation, View view = View::All) {
    return SceneCommand{.operation = std::move(operation), .view = view};
}

// `<instance> <x> <y> <z>`, and `<instance> <factor>` when `single` is allowed.
struct Values {
    std::string instance;
    glm::vec3 value{0.0F};
};
[[nodiscard]] std::expected<Values, std::string> parseValues(const CommandInfo& command,
                                                             Arguments arguments, bool single) {
    if (arguments.empty()) {
        return wrongUse(command, "The instance is missing.");
    }
    const auto numbers = parseFloats(arguments.subspan(1));
    if (!numbers) {
        const std::string hint = arguments.size() > (single ? 2U : 4U)
                                     ? numbers.error() + " A name with spaces needs double quotes."
                                     : numbers.error();
        return wrongUse(command, hint);
    }
    if (single && numbers->size() == 1) {
        return Values{.instance = arguments[0], .value = glm::vec3{numbers->front()}};
    }
    if (numbers->size() != 3) {
        return wrongUse(command,
                        single ? "One or three numbers are needed." : "Three numbers are needed.");
    }
    return Values{.instance = arguments[0], .value = {(*numbers)[0], (*numbers)[1], (*numbers)[2]}};
}

[[nodiscard]] Parsed parseMatrix(const CommandInfo& command, Arguments arguments) {
    if (arguments.size() == 1) {
        return sceneCommand(operations::DescribeInstance{.instance = arguments[0]}, View::Matrix);
    }
    const auto numbers = parseFloats(arguments.subspan(1));
    if (!numbers) {
        return wrongUse(command, numbers.error());
    }
    if (numbers->size() != 16 && numbers->size() != 12) {
        return wrongUse(command, std::format("16 numbers are needed (or 12, without the last "
                                             "row), not {}.",
                                             numbers->size()));
    }
    glm::mat4 matrix{1.0F};
    for (std::size_t i = 0; i < numbers->size(); ++i) {
        // Written row by row, glm stores columns.
        matrix[static_cast<int>(i % 4)][static_cast<int>(i / 4)] = (*numbers)[i];
    }
    return sceneCommand(operations::SetMatrix{.instance = arguments[0], .matrix = matrix});
}

[[nodiscard]] Parsed parseHelp(Arguments arguments) {
    if (arguments.empty()) {
        return HelpCommand{};
    }
    std::string_view name = arguments[0];
    if (name.starts_with('/')) {
        name.remove_prefix(1);
    }
    if (const CommandInfo* found = findCommand(name); found != nullptr) {
        return HelpCommand{.command = found};
    }
    return std::unexpected(
        std::format("There is no command '/{}'. /help lists the commands.", name));
}

[[nodiscard]] Parsed parsePlacement(const CommandInfo& command, Arguments arguments) {
    const bool isScale = command.name == "scale" || command.name == "resize";
    auto values = parseValues(command, arguments, isScale);
    if (!values) {
        return std::unexpected(std::move(values.error()));
    }
    const bool changes =
        command.name == "move" || command.name == "rotate" || command.name == "resize";
    const ChangeMode mode = changes ? ChangeMode::Change : ChangeMode::Set;
    if (isScale) {
        return sceneCommand(operations::ChangeScale{
            .instance = std::move(values->instance), .factors = values->value, .mode = mode});
    }
    if (command.name == "rotation" || command.name == "rotate") {
        return sceneCommand(operations::ChangeRotation{
            .instance = std::move(values->instance), .degrees = values->value, .mode = mode});
    }
    return sceneCommand(operations::ChangePosition{
        .instance = std::move(values->instance), .value = values->value, .mode = mode});
}

struct ArgumentCount {
    std::size_t least{0};
    std::size_t most{0};
};

// Commands whose number of arguments does not depend on numbers.
[[nodiscard]] std::optional<ArgumentCount> argumentCount(std::string_view name) {
    if (name == "list" || name == "models" || name == "undo" || name == "clear" ||
        name == "settings" || name == "pause" || name == "resume") {
        return ArgumentCount{.least = 0, .most = 0};
    }
    if (name == "help" || name == "snapshot") {
        return ArgumentCount{.least = 0, .most = 1};
    }
    if (name == "info" || name == "bounds" || name == "hide" || name == "show") {
        return ArgumentCount{.least = 1, .most = 1};
    }
    if (name == "delete") {
        return ArgumentCount{.least = 1, .most = 2};
    }
    if (name == "add") {
        return ArgumentCount{.least = 1, .most = 3};
    }
    if (name == "rename" || name == "set") {
        return ArgumentCount{.least = 2, .most = 2};
    }
    if (name == "matrix") {
        return ArgumentCount{.least = 1, .most = 17};
    }
    return std::nullopt;
}

// `/add` and `/delete` need the word `mesh` or `instance`, so that nothing larger than intended is
// added or deleted. `arguments` is not empty.
[[nodiscard]] Parsed parseAdd(const CommandInfo& command, Arguments arguments) {
    const bool mesh = scene::sameName(arguments[0], "mesh");
    if (!mesh && !scene::sameName(arguments[0], "instance")) {
        return std::unexpected(
            std::format("Nothing was added. Say what to add:\n"
                        "/add mesh {0} loads the model {0}.\n"
                        "/add instance {0} adds another instance of the loaded mesh {0}.",
                        quoted(arguments[0])));
    }
    if (arguments.size() == 1) {
        return wrongUse(command, mesh ? "The model is missing." : "The mesh is missing.");
    }
    const auto name = arguments.size() > 2 ? std::optional{arguments[2]} : std::nullopt;
    if (mesh) {
        return sceneCommand(operations::AddMesh{.model = arguments[1], .name = name});
    }
    return sceneCommand(operations::AddInstance{.mesh = arguments[1], .name = name});
}

[[nodiscard]] Parsed parseDelete(const CommandInfo& command, Arguments arguments) {
    const bool mesh = scene::sameName(arguments[0], "mesh");
    if (!mesh && !scene::sameName(arguments[0], "instance")) {
        return std::unexpected(
            std::format("Nothing was deleted. Say what to delete:\n"
                        "/delete instance {0} deletes one instance; its mesh stays loaded.\n"
                        "/delete mesh {0} deletes a mesh with all its instances.",
                        quoted(arguments[0])));
    }
    if (arguments.size() == 1) {
        return wrongUse(command, mesh ? "The mesh is missing." : "The instance is missing.");
    }
    if (mesh) {
        return sceneCommand(operations::DeleteMesh{.mesh = arguments[1]});
    }
    return sceneCommand(operations::DeleteInstance{.instance = arguments[1]});
}

constexpr std::array<std::string_view, 6> kViews = {"front", "back", "left",
                                                    "right", "top",  "bottom"};

// The part after `/camera`: `arguments` starts with what to do.
[[nodiscard]] Parsed parseCamera(const CommandInfo& command, Arguments arguments) {
    if (arguments.empty()) {
        return sceneCommand(operations::DescribeCamera{});
    }
    const auto is = [&](std::string_view word) { return scene::sameName(arguments[0], word); };
    const Arguments rest = arguments.subspan(1);
    if (is("frame")) {
        if (rest.size() != 1) {
            return wrongUse(command, rest.empty() ? "The object is missing."
                                                  : "Too many arguments. A name with spaces needs "
                                                    "double quotes.");
        }
        return sceneCommand(operations::FrameObject{.object = rest[0]});
    }
    const auto numbers = parseFloats(rest);
    if (!numbers) {
        return wrongUse(command, numbers.error());
    }
    if (is("position") || is("look")) {
        if (numbers->size() != 3) {
            return wrongUse(command, "Three numbers are needed.");
        }
        const glm::vec3 point{(*numbers)[0], (*numbers)[1], (*numbers)[2]};
        if (is("look")) {
            return sceneCommand(operations::LookAt{.point = point});
        }
        return sceneCommand(operations::PlaceCamera{.position = point});
    }
    if (is("orbit")) {
        if (numbers->empty() || numbers->size() > 2) {
            return wrongUse(command, "One or two angles are needed.");
        }
        return sceneCommand(operations::Orbit{.right = numbers->front(),
                                              .up = numbers->size() == 2 ? numbers->back() : 0.0F});
    }
    if (is("closer") || is("farther")) {
        if (numbers->size() > 1) {
            return wrongUse(command, "Only one factor is possible.");
        }
        return sceneCommand(operations::ChangeDistance{
            .closer = is("closer"),
            .factor =
                numbers->empty() ? operations::ChangeDistance::kDefaultFactor : numbers->front()});
    }
    const auto view = std::ranges::find_if(kViews, is);
    if (view == kViews.end() && !is("reset")) {
        return wrongUse(command,
                        std::format("'{}' is nothing that the camera can do.", arguments[0]));
    }
    if (!rest.empty()) {
        return wrongUse(command, std::format("Nothing can follow '{}'.", arguments[0]));
    }
    if (view == kViews.end()) {
        return sceneCommand(operations::ResetCamera{});
    }
    return sceneCommand(operations::ViewFrom{
        .view = static_cast<scene::FixedView>(std::distance(kViews.begin(), view))});
}

[[nodiscard]] Parsed parseSet(const CommandInfo& command, Arguments arguments) {
    const auto setting = operations::parseSetting(arguments[0]);
    if (!setting) {
        std::string names;
        for (const operations::Setting one : operations::kSettings) {
            names += (names.empty() ? "" : ", ") + std::string{operations::settingName(one)};
        }
        return wrongUse(
            command, std::format("There is no setting '{}'. Settings: {}.", arguments[0], names));
    }
    return sceneCommand(operations::ChangeSetting{.setting = *setting, .value = arguments[1]});
}

// Commands of the viewer that have at most a name after them.
[[nodiscard]] std::optional<Command> parseShort(std::string_view name, Arguments arguments) {
    using operations::Setting;
    if (name == "clear") {
        return sceneCommand(operations::ClearScene{});
    }
    if (name == "hide" || name == "show") {
        return sceneCommand(
            operations::SetVisible{.instance = arguments[0], .visible = name == "show"});
    }
    if (name == "settings") {
        return sceneCommand(operations::DescribeSettings{});
    }
    if (name == "pause" || name == "resume") {
        return sceneCommand(operations::ChangeSetting{.setting = Setting::Pause,
                                                      .value = name == "pause" ? "on" : "off"});
    }
    if (name == "snapshot") {
        return sceneCommand(operations::SaveSnapshot{
            .name = arguments.empty() ? std::nullopt : std::optional{arguments[0]}});
    }
    return std::nullopt;
}

[[nodiscard]] Parsed parseArguments(const CommandInfo& command, Arguments arguments) {
    if (const auto count = argumentCount(command.name); count) {
        if (arguments.size() < count->least) {
            return wrongUse(command, "Something is missing.");
        }
        if (arguments.size() > count->most) {
            return wrongUse(command, count->most == 0
                                         ? "This command has no arguments."
                                         : "Too many arguments. A name with spaces needs double "
                                           "quotes.");
        }
    }
    const std::string_view name = command.name;
    if (auto parsed = parseShort(name, arguments); parsed) {
        return std::move(*parsed);
    }
    if (name == "help") {
        return parseHelp(arguments);
    }
    if (name == "camera") {
        return parseCamera(command, arguments);
    }
    if (name == "set") {
        return parseSet(command, arguments);
    }
    if (name == "list") {
        return sceneCommand(operations::ListScene{});
    }
    if (name == "models") {
        return sceneCommand(operations::ListModels{});
    }
    if (name == "undo") {
        return sceneCommand(operations::Undo{});
    }
    if (name == "info") {
        return sceneCommand(operations::DescribeObject{.object = arguments[0]});
    }
    if (name == "delete") {
        return parseDelete(command, arguments);
    }
    if (name == "add") {
        return parseAdd(command, arguments);
    }
    if (name == "rename") {
        return sceneCommand(operations::RenameObject{.object = arguments[0], .name = arguments[1]});
    }
    if (name == "matrix") {
        return parseMatrix(command, arguments);
    }
    if (name == "bounds") {
        return sceneCommand(operations::DescribeObject{.object = arguments[0]}, View::Bounds);
    }
    return parsePlacement(command, arguments);
}

}  // namespace

std::span<const CommandInfo> commands() noexcept {
    return kCommands;
}

const CommandInfo* findCommand(std::string_view name) noexcept {
    for (const CommandInfo& command : kCommands) {
        if (scene::sameName(command.name, name)) {
            return &command;
        }
    }
    return nullptr;
}

std::expected<Command, std::string> parseCommand(std::string_view text) {
    text.remove_prefix(std::min<std::size_t>(1, text.size()));  // the slash
    const std::size_t end = std::min(text.find_first_of(kSpace), text.size());
    const std::string_view name = text.substr(0, end);
    const CommandInfo* command = findCommand(name);
    if (command == nullptr) {
        std::string known;
        for (const CommandInfo& c : kCommands) {
            known += std::format("{}/{}", known.empty() ? "" : " ", c.name);
        }
        return std::unexpected(std::format("There is no command '/{}'. Commands: {}", name, known));
    }
    const auto arguments = split(text.substr(end));
    if (!arguments) {
        return wrongUse(*command, arguments.error());
    }
    return parseArguments(*command, *arguments);
}

std::string quoted(const std::string& word) {
    return word.empty() || word.find_first_of(kSpace) != std::string::npos
               ? std::format("\"{}\"", word)
               : word;
}

std::string formatNumber(float value) {
    return std::format("{:.6g}", value == 0.0F ? 0.0F : value);
}

std::string formatCommand(const operations::Operation& operation) {
    using namespace operations;
    const auto named = [](std::string_view command, const std::string& object,
                          const std::optional<std::string>& name = std::nullopt) {
        return std::format("{} {}{}", command, quoted(object), name ? " " + quoted(*name) : "");
    };
    const auto triple = [](const glm::vec3& v) {
        return std::format("{} {} {}", formatNumber(v.x), formatNumber(v.y), formatNumber(v.z));
    };
    const auto placed = [&](std::string_view set, std::string_view change, ChangeMode mode,
                            const std::string& instance, const glm::vec3& v) {
        return std::format("{} {} {}", mode == ChangeMode::Set ? set : change, quoted(instance),
                           triple(v));
    };
    return std::visit(
        Overloaded{
            [](const ListScene&) { return std::string{"/list"}; },
            [](const ListModels&) { return std::string{"/models"}; },
            [](const Undo&) { return std::string{"/undo"}; },
            [](const ClearScene&) { return std::string{"/clear"}; },
            [](const DescribeSettings&) { return std::string{"/settings"}; },
            [](const DescribeCamera&) { return std::string{"/camera"}; },
            [](const ResetCamera&) { return std::string{"/camera reset"}; },
            [&](const SetVisible& o) { return named(o.visible ? "/show" : "/hide", o.instance); },
            [&](const SaveSnapshot& o) {
                return o.name ? named("/snapshot", *o.name) : std::string{"/snapshot"};
            },
            [](const ChangeSetting& o) {
                if (o.setting == Setting::Pause && (o.value == "on" || o.value == "off")) {
                    return std::string{o.value == "on" ? "/pause" : "/resume"};
                }
                return std::format("/set {} {}", settingName(o.setting), quoted(o.value));
            },
            [&](const FrameObject& o) { return named("/camera frame", o.object); },
            [](const ViewFrom& o) {
                return std::format("/camera {}", kViews.at(static_cast<std::size_t>(o.view)));
            },
            [&](const PlaceCamera& o) { return "/camera position " + triple(o.position); },
            [&](const LookAt& o) { return "/camera look " + triple(o.point); },
            [](const Orbit& o) {
                return std::format("/camera orbit {}{}", formatNumber(o.right),
                                   o.up == 0.0F ? "" : " " + formatNumber(o.up));
            },
            [](const ChangeDistance& o) {
                return std::format("/camera {} {}", o.closer ? "closer" : "farther",
                                   formatNumber(o.factor));
            },
            [&](const DescribeObject& o) { return named("/info", o.object); },
            [&](const DescribeInstance& o) { return named("/info", o.instance); },
            [&](const AddMesh& o) { return named("/add mesh", o.model, o.name); },
            [&](const AddInstance& o) { return named("/add instance", o.mesh, o.name); },
            // Not run yet: whether it is loaded is not decided.
            [&](const AddObject& o) { return named("/add mesh", o.model, o.name); },
            [&](const DeleteInstance& o) { return named("/delete instance", o.instance); },
            [&](const DeleteMesh& o) { return named("/delete mesh", o.mesh); },
            [&](const RenameObject& o) { return named("/rename", o.object, o.name); },
            [&](const ChangePosition& o) {
                return placed("/position", "/move", o.mode, o.instance, o.value);
            },
            [&](const ChangeRotation& o) {
                return placed("/rotation", "/rotate", o.mode, o.instance, o.degrees);
            },
            [&](const ChangeScale& o) {
                if (o.factors.x == o.factors.y && o.factors.y == o.factors.z) {
                    return std::format("{} {} {}", o.mode == ChangeMode::Set ? "/scale" : "/resize",
                                       quoted(o.instance), formatNumber(o.factors.x));
                }
                return placed("/scale", "/resize", o.mode, o.instance, o.factors);
            },
            [&](const SetMatrix& o) {
                std::string text = named("/matrix", o.instance);
                for (int i = 0; i < 12; ++i) {
                    text += " " + formatNumber(o.matrix[i % 4][i / 4]);
                }
                return text;
            },
        },
        operation);
}

}  // namespace rtx::assistant
