#pragma once

#include "operations/operation.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <variant>

// Text commands of the chat (specs/010-scene-commands/contracts/commands.md). This is only a way to
// write an operation; everything about the scene is decided by the operation itself.
namespace rtx::assistant {

struct CommandInfo {
    std::string_view name;  // without the slash
    std::string_view arguments;
    std::string_view summary;
    std::string_view details;  // for `/help <command>`; may be empty
};

[[nodiscard]] std::span<const CommandInfo> commands() noexcept;
[[nodiscard]] const CommandInfo* findCommand(std::string_view name) noexcept;

// What the user wants to see of an object's description.
enum class View : std::uint8_t { All, Matrix, SceneBounds, MeshBounds };

struct SceneCommand {
    operations::Operation operation;
    View view{View::All};
};
struct HelpCommand {
    const CommandInfo* command{nullptr};  // null: all commands
};
using Command = std::variant<SceneCommand, HelpCommand>;

[[nodiscard]] constexpr bool isCommand(std::string_view text) noexcept {
    return text.starts_with('/');
}

// Parses a message that starts with `/`. The error is an answer for the user.
[[nodiscard]] std::expected<Command, std::string> parseCommand(std::string_view text);

}  // namespace rtx::assistant
