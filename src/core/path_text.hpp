#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace rtx::core {

// Paths as text for the user and back. path::string() cannot hold every name on Windows.
[[nodiscard]] inline std::string utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}
[[nodiscard]] inline std::filesystem::path pathFromUtf8(std::string_view text) {
    return std::filesystem::path{std::u8string{text.begin(), text.end()}};
}

}  // namespace rtx::core
