#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace rtx::ui {

// Errors stay under "Messages" until the user clears them. They also appear over the picture for a
// while, together with short notes about what a click did.
class MessageLog {
public:
    static constexpr double kErrorSeconds = 15.0;
    static constexpr double kNoteSeconds = 6.0;
    static constexpr std::size_t kMostOverPicture = 3;

    void add(std::string message);
    void clear();
    [[nodiscard]] std::span<const std::string> messages() const noexcept { return messages_; }
    [[nodiscard]] bool empty() const noexcept { return messages_.empty(); }

    struct OverPicture {
        std::string text;
        bool error{true};
        std::optional<double> since = std::nullopt;  // when it was first seen
    };
    // Only over the picture: an error of the chat while it is not shown, or a note.
    void showError(std::string text) { show({.text = std::move(text), .error = true}); }
    void showNote(std::string text) { show({.text = std::move(text), .error = false}); }
    // What is there at `now` (seconds), the newest first. Call it once per frame.
    [[nodiscard]] std::span<const OverPicture> overPicture(double now);
    // The user has closed the one with this index.
    void dismiss(std::size_t index);

private:
    void show(OverPicture message);

    std::vector<std::string> messages_;  // newest first
    std::vector<OverPicture> over_;      // newest first
};

}  // namespace rtx::ui
