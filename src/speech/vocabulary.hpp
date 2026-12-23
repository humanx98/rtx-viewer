#pragma once

#include "core/error.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::speech {

// The user's terms, given to the recogniser as a hint for their spelling.
struct Vocabulary {
    std::vector<std::string> terms;

    // The terms as one line of text; empty when there are none.
    [[nodiscard]] std::string prompt() const;
};

// One term per line; `#` starts a comment; blank lines and repeated terms are dropped. Accepts a
// UTF-8 byte order mark and Windows line endings, which editors on Windows add.
[[nodiscard]] Vocabulary parseVocabulary(std::string_view text);

[[nodiscard]] std::expected<Vocabulary, core::Error>
loadVocabulary(const std::filesystem::path& path);

}  // namespace rtx::speech
