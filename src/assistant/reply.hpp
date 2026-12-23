#pragma once

#include <cstddef>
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

// An answer of the viewer in the chat.
struct Reply {
    std::vector<std::variant<std::string, Table>> blocks;
    bool error{false};
};

// The reply as plain text, tables as lines with `|` between the cells (log, tests).
[[nodiscard]] std::string plainText(const Reply& reply);

}  // namespace rtx::assistant
