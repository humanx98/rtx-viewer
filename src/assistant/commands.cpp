#include "assistant/commands.hpp"

#include "scene/names.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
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
    CommandInfo{
        .name = "list", .arguments = "", .summary = "List the objects of the scene", .details = {}},
    CommandInfo{.name = "info",
                .arguments = "<object>",
                .summary = "Position, rotation, scale, matrix, bounding box, size, triangles",
                .details = {}},
    CommandInfo{.name = "bounds",
                .arguments = "<object> [mesh]",
                .summary = "Bounding box and size in the scene",
                .details = "With 'mesh': in the mesh's own coordinates, as in the file."},
    CommandInfo{.name = "matrix",
                .arguments = "<object> [16 numbers]",
                .summary = "Show the matrix, or set it",
                .details = "The numbers are given row by row; 12 numbers leave out the last row "
                           "0 0 0 1. The matrix leads from the mesh's own coordinates to the "
                           "scene."},
    CommandInfo{.name = "position",
                .arguments = "<object> <x> <y> <z>",
                .summary = "Put the centre of the object there",
                .details = "Y is up. A loaded object is at 0 0 0."},
    CommandInfo{.name = "move",
                .arguments = "<object> <x> <y> <z>",
                .summary = "Move the object by this distance",
                .details = {}},
    CommandInfo{.name = "rotation",
                .arguments = "<object> <x> <y> <z>",
                .summary = "Set the rotation in degrees",
                .details = "Angles around the axes of the scene, applied in the order X, Y, Z. "
                           "The object turns around its centre."},
    CommandInfo{.name = "rotate",
                .arguments = "<object> <x> <y> <z>",
                .summary = "Rotate the object further, in degrees",
                .details = "Angles around the axes of the scene, applied in the order X, Y, Z "
                           "after the present rotation."},
    CommandInfo{.name = "scale",
                .arguments = "<object> <factor> | <x> <y> <z>",
                .summary = "Set the scale; 1 is the size after loading",
                .details = "After loading, the largest side is 2 units long. A negative value "
                           "mirrors the object."},
    CommandInfo{.name = "resize",
                .arguments = "<object> <factor> | <x> <y> <z>",
                .summary = "Multiply the present scale",
                .details = {}},
    CommandInfo{.name = "models",
                .arguments = "",
                .summary = "List the models that can be added",
                .details = {}},
    CommandInfo{.name = "add",
                .arguments = "<model> [name]",
                .summary = "Add a model to the scene",
                .details = "The model is an OBJ file in the assets folder, written without its "
                           "extension, or a sample."},
    CommandInfo{.name = "duplicate",
                .arguments = "<object> [name]",
                .summary = "Copy an object",
                .details = "The copy is at the same place as the original."},
    CommandInfo{.name = "rename",
                .arguments = "<object> <name>",
                .summary = "Rename an object",
                .details = {}},
    CommandInfo{
        .name = "delete", .arguments = "<object>", .summary = "Delete an object", .details = {}},
    CommandInfo{.name = "undo",
                .arguments = "",
                .summary = "Take the last change of the scene back",
                .details = "A deleted object is read from its file again."},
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

// `<object> <x> <y> <z>`, and `<object> <factor>` when `single` is allowed.
struct Values {
    std::string object;
    glm::vec3 value{0.0F};
};
[[nodiscard]] std::expected<Values, std::string> parseValues(const CommandInfo& command,
                                                             Arguments arguments, bool single) {
    if (arguments.empty()) {
        return wrongUse(command, "The object is missing.");
    }
    const auto numbers = parseFloats(arguments.subspan(1));
    if (!numbers) {
        const std::string hint = arguments.size() > (single ? 2U : 4U)
                                     ? numbers.error() + " A name with spaces needs double quotes."
                                     : numbers.error();
        return wrongUse(command, hint);
    }
    if (single && numbers->size() == 1) {
        return Values{.object = arguments[0], .value = glm::vec3{numbers->front()}};
    }
    if (numbers->size() != 3) {
        return wrongUse(command,
                        single ? "One or three numbers are needed." : "Three numbers are needed.");
    }
    return Values{.object = arguments[0], .value = {(*numbers)[0], (*numbers)[1], (*numbers)[2]}};
}

[[nodiscard]] Parsed parseMatrix(const CommandInfo& command, Arguments arguments) {
    if (arguments.size() == 1) {
        return sceneCommand(operations::DescribeObject{.object = arguments[0]}, View::Matrix);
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
    return sceneCommand(operations::SetMatrix{.object = arguments[0], .matrix = matrix});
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
            .object = std::move(values->object), .factors = values->value, .mode = mode});
    }
    if (command.name == "rotation" || command.name == "rotate") {
        return sceneCommand(operations::ChangeRotation{
            .object = std::move(values->object), .degrees = values->value, .mode = mode});
    }
    return sceneCommand(operations::ChangePosition{
        .object = std::move(values->object), .value = values->value, .mode = mode});
}

struct ArgumentCount {
    std::size_t least{0};
    std::size_t most{0};
};

// Commands whose number of arguments does not depend on numbers.
[[nodiscard]] std::optional<ArgumentCount> argumentCount(std::string_view name) {
    if (name == "list" || name == "models" || name == "undo") {
        return ArgumentCount{.least = 0, .most = 0};
    }
    if (name == "help") {
        return ArgumentCount{.least = 0, .most = 1};
    }
    if (name == "info" || name == "delete") {
        return ArgumentCount{.least = 1, .most = 1};
    }
    if (name == "bounds" || name == "add" || name == "duplicate") {
        return ArgumentCount{.least = 1, .most = 2};
    }
    if (name == "rename") {
        return ArgumentCount{.least = 2, .most = 2};
    }
    if (name == "matrix") {
        return ArgumentCount{.least = 1, .most = 17};
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::string> second(Arguments arguments) {
    return arguments.size() > 1 ? std::optional{arguments[1]} : std::nullopt;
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
    if (name == "help") {
        return parseHelp(arguments);
    }
    if (name == "list") {
        return sceneCommand(operations::ListObjects{});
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
        return sceneCommand(operations::DeleteObject{.object = arguments[0]});
    }
    if (name == "add") {
        return sceneCommand(operations::AddModel{.model = arguments[0], .name = second(arguments)});
    }
    if (name == "duplicate") {
        return sceneCommand(
            operations::DuplicateObject{.object = arguments[0], .name = second(arguments)});
    }
    if (name == "rename") {
        return sceneCommand(operations::RenameObject{.object = arguments[0], .name = arguments[1]});
    }
    if (name == "matrix") {
        return parseMatrix(command, arguments);
    }
    if (name == "bounds") {
        if (arguments.size() == 1) {
            return sceneCommand(operations::DescribeObject{.object = arguments[0]},
                                View::SceneBounds);
        }
        if (!scene::sameName(arguments[1], "mesh")) {
            return wrongUse(command, std::format("'{}' is not known here.", arguments[1]));
        }
        return sceneCommand(operations::DescribeObject{.object = arguments[0]}, View::MeshBounds);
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

}  // namespace rtx::assistant
