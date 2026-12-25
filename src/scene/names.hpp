#pragma once

#include "core/error.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Names of objects and models (specs/010-scene-commands/spec.md, FR-009 to FR-011).
namespace rtx::scene {

// Compares names; upper and lower case of A-Z are the same.
[[nodiscard]] bool sameName(std::string_view a, std::string_view b) noexcept;
// Order for lists: like sameName(), then by the exact text.
[[nodiscard]] bool nameLess(std::string_view a, std::string_view b) noexcept;

// Characters of UTF-8 text, not bytes.
[[nodiscard]] std::size_t characterCount(std::string_view text);

// The name without white space at both ends, or why it cannot be used.
[[nodiscard]] std::expected<std::string, core::Error> checkedName(std::string_view name);

// Object name for a model file: the file name without its extension.
[[nodiscard]] std::string nameFromFile(const std::filesystem::path& path);

// `name`, or with the next free number at its end: "lucy", "lucy-2", "lucy-3".
[[nodiscard]] std::string uniqueName(const std::string& name,
                                     const std::function<bool(std::string_view)>& taken);

// `base` with the lowest number that is free among `present`: "lucy_1", "lucy_2".
[[nodiscard]] std::string numberedName(std::string_view base,
                                       std::span<const std::string_view> present);

// The number of "3"; nothing for any other text.
[[nodiscard]] std::optional<std::uint32_t> parseNumber(std::string_view text) noexcept;

}  // namespace rtx::scene
