#pragma once

#include "assistant/assistant.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// What the chat shows where: the commands of Claude are folded under its answer
// (specs/015-viewer-ui/research.md, R3).
namespace rtx::ui {

// The entry is folded under a later answer of the same message.
[[nodiscard]] bool isFolded(std::span<const assistant::ChatEntry> history, std::size_t index);

// What is folded under the entry `index`, in order.
[[nodiscard]] std::vector<std::size_t> foldedUnder(std::span<const assistant::ChatEntry> history,
                                                   std::size_t index);

// "1 change", "3 changes, taken back"
[[nodiscard]] std::string describe(const assistant::Changes& changes);

// Whether the button for taking back can be offered. `newest`: SceneOperations::newestChange().
[[nodiscard]] bool canTakeBack(const assistant::Changes& changes, std::uint64_t newest) noexcept;

// The entry as text for the clipboard.
[[nodiscard]] std::string copyText(const assistant::ChatEntry& entry);

}  // namespace rtx::ui
