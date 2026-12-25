#pragma once

#include "assistant/reply.hpp"
#include "operations/scene_operations.hpp"

#include <functional>
#include <string_view>

namespace rtx::assistant {

// Runs the text commands of the chat on the scene operations and answers them.
class CommandChat {
public:
    using Answer = std::function<void(Reply)>;

    // `operations` must outlive this object, and both what `answer` uses and this object the
    // operations that are still queued.
    CommandChat(operations::SceneOperations& operations, Answer answer);

    // `text` starts with `/`. The answer may come later: scene operations wait for loading models.
    void run(std::string_view text);

private:
    operations::SceneOperations* operations_;
    Answer answer_;
};

}  // namespace rtx::assistant
