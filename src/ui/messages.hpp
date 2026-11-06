#pragma once

#include <span>
#include <string>
#include <vector>

namespace rtx::ui {

// Error and status messages shown at the bottom of the Stats panel, newest first; they stay
// until the user clears them.
class MessageLog {
public:
    void add(std::string message);
    void clear() { messages_.clear(); }
    [[nodiscard]] std::span<const std::string> messages() const noexcept { return messages_; }
    [[nodiscard]] bool empty() const noexcept { return messages_.empty(); }

    // Draws the "Messages" section with a Clear button into the current ImGui window.
    void draw();

private:
    std::vector<std::string> messages_;  // newest first
};

}  // namespace rtx::ui
