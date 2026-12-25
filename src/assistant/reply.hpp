#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace rtx::assistant {

// Cells row by row. The first row can be a header.
struct Table {
    std::size_t columns{0};
    bool header{false};
    std::vector<std::string> cells;

    [[nodiscard]] std::size_t rows() const noexcept {
        return columns == 0 ? 0 : cells.size() / columns;
    }
};

// What a message has changed.
struct Changes {
    std::size_t count{0};
    // SceneOperations::newestChange() after them; 0: one undo does not take back all of them.
    std::uint64_t mark{0};
    bool undone{false};  // with the button of this reply
};

// An answer of the viewer in the chat.
struct Reply {
    std::vector<std::variant<std::string, Table>> blocks;
    bool error{false};
    std::optional<Changes> changes = std::nullopt;
    std::uint64_t turn{0};  // the message to Claude that it belongs to; 0: none
    bool detail{false};     // what Claude did for the answer that follows
};

// The reply as plain text, tables as lines with `|` between the cells (log, tests).
[[nodiscard]] std::string plainText(const Reply& reply);

}  // namespace rtx::assistant
