#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace rtx::speech {

// Whether UTF-8 `text` has a letter that Russian uses and Ukrainian does not: ё, ъ, ы, э, in either
// case. `before` is the byte in front of `text`: a token of a speech model can end in the middle of
// a letter.
[[nodiscard]] constexpr bool hasRussianLetter(std::string_view text, char before = '\0') noexcept {
    constexpr std::array<std::string_view, 8> kLetters = {
        "\xD1\x91", "\xD1\x8A", "\xD1\x8B", "\xD1\x8D",   // ё ъ ы э
        "\xD0\x81", "\xD0\xAA", "\xD0\xAB", "\xD0\xAD"};  // Ё Ъ Ы Э
    return std::ranges::any_of(kLetters, [&](std::string_view letter) {
        return text.contains(letter) ||
               (!text.empty() && before == letter[0] && text.front() == letter[1]);
    });
}

}  // namespace rtx::speech
