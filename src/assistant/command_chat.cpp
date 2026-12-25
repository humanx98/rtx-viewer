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
    operations_->submit(std::move(sceneCommand.operation), [this, view = sceneCommand.view](
                                                               const operations::Result& result) {
        Reply reply = result ? describe(*result, view) : failure(result.error().message);
        if (result && operations::isChange(*result)) {
            reply.changes = Changes{.count = 1, .mark = operations_->newestChange()};
        }
        answer_(std::move(reply));
    });
}

}  // namespace rtx::assistant
