#include "assistant/command_chat.hpp"

#include "assistant/commands.hpp"
#include "assistant/replies.hpp"

#include <utility>
#include <variant>

namespace rtx::assistant {

CommandChat::CommandChat(operations::SceneOperations& operations, Answer answer)
    : operations_(&operations), answer_(std::move(answer)) {}

void CommandChat::run(std::string_view text) {
    auto command = parseCommand(text);
    if (!command) {
        answer_(failure(std::move(command.error())));
        return;
    }
    if (const auto* help = std::get_if<HelpCommand>(&*command); help != nullptr) {
        answer_(describe(*help));
        return;
    }
    auto& sceneCommand = std::get<SceneCommand>(*command);
    operations_->submit(
        std::move(sceneCommand.operation),
        [answer = answer_, view = sceneCommand.view](const operations::Result& result) {
            answer(result ? describe(*result, view) : failure(result.error().message));
        });
}

}  // namespace rtx::assistant
