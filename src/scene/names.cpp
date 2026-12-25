#include "scene/names.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <memory>
#include <ranges>
#include <system_error>
#include <vector>

namespace rtx::scene {

namespace {

constexpr std::size_t kLongestName = 64;

[[nodiscard]] constexpr char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] constexpr bool isDigit(char c) noexcept {
    return c >= '0' && c <= '9';
}

[[nodiscard]] constexpr bool isControl(char c) noexcept {
    return (c >= 0 && c < ' ') || c == '\x7F';
}

}  // namespace

std::size_t characterCount(std::string_view text) {
    // UTF-8: every byte except the continuation bytes starts a character.
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

bool sameName(std::string_view a, std::string_view b) noexcept {
    return std::ranges::equal(a, b, {}, lower, lower);
}

bool nameLess(std::string_view a, std::string_view b) noexcept {
    if (sameName(a, b)) {
        return a < b;
    }
    return std::ranges::lexicographical_compare(a, b, {}, lower, lower);
}

std::expected<std::string, core::Error> checkedName(std::string_view name) {
    const auto refuse = [](std::string why) {
        return core::makeError(core::ErrorCode::InvalidArgument, std::move(why));
    };
    const std::size_t first = name.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        return refuse("A name cannot be empty.");
    }
    name = name.substr(first, name.find_last_not_of(' ') - first + 1);
    if (characterCount(name) > kLongestName) {
        return refuse(std::format("A name can have at most {} characters.", kLongestName));
    }
    if (name.contains('"') || std::ranges::any_of(name, isControl)) {
        return refuse("A name cannot contain double quotes or line breaks.");
    }
    if (name.starts_with('#') || std::ranges::all_of(name, isDigit)) {
        return refuse(std::format("'{}' cannot be a name: it looks like an id.", name));
    }
    return std::string{name};
}

std::string nameFromFile(const std::filesystem::path& path) {
    std::string name = path.stem().string();
    std::ranges::replace(name, '"', '\'');
    return name;
}

std::string uniqueName(const std::string& name,
                       const std::function<bool(std::string_view)>& taken) {
    if (!taken(name)) {
        return name;
    }
    std::string_view base = name;
    std::uint32_t number = 1;
    if (const std::size_t dash = base.rfind('-'); dash != std::string_view::npos && dash > 0) {
        // A number with leading zeros belongs to the name: "scan-010" is followed by "scan-010-2".
        const std::string_view end = base.substr(dash + 1);
        if (const auto present = parseNumber(end); present && !end.starts_with('0')) {
            base = base.substr(0, dash);
            number = *present;
        }
    }
    std::string result;
    do {
        ++number;
        result = std::format("{}-{}", base, number);
    } while (taken(result));
    return result;
}

std::string numberedName(std::string_view base, std::span<const std::string_view> present) {
    // Of n names, at least one of the numbers 1 to n + 1 is free.
    std::vector<bool> taken(present.size() + 2);
    for (const std::string_view name : present) {
        if (name.size() < base.size() + 2 || name[base.size()] != '_' ||
            !sameName(name.substr(0, base.size()), base)) {
            continue;
        }
        const std::string_view end = name.substr(base.size() + 1);
        if (const auto number = parseNumber(end);
            number && !end.starts_with('0') && *number < taken.size()) {
            taken[*number] = true;
        }
    }
    const auto free = std::find(taken.begin() + 1, taken.end(), false);
    return std::format("{}_{}", base, free - taken.begin());
}

std::optional<std::uint32_t> parseNumber(std::string_view text) noexcept {
    std::uint32_t value = 0;
    const char* const end = std::to_address(text.end());
    const auto [rest, error] = std::from_chars(std::to_address(text.begin()), end, value);
    if (text.empty() || error != std::errc{} || rest != end) {
        return std::nullopt;
    }
    return value;
}

}  // namespace rtx::scene
