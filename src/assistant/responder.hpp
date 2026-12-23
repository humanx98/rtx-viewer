#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace rtx::assistant {

// Who answers the messages that are not commands.
struct Responder {
    bool claude{false};  // false: the local model
    // Short names always mean the newest model of their kind.
    std::vector<std::string> claudeModels{"haiku", "sonnet", "opus"};
    std::size_t claudeModel{0};

    [[nodiscard]] const std::string& model() const { return claudeModels[claudeModel]; }
};

}  // namespace rtx::assistant
