#include "core/json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <system_error>

namespace rtx::core::json {

namespace {

constexpr int kDeepest = 64;
constexpr std::string_view kReplacement = "\xEF\xBF\xBD";

void appendUtf8(std::string& out, std::uint32_t code) {
    const auto add = [&](std::uint32_t byte) { out += static_cast<char>(byte); };
    if (code < 0x80) {
        add(code);
    } else if (code < 0x800) {
        add(0xC0U | (code >> 6U));
        add(0x80U | (code & 0x3FU));
    } else if (code < 0x10000) {
        add(0xE0U | (code >> 12U));
        add(0x80U | ((code >> 6U) & 0x3FU));
        add(0x80U | (code & 0x3FU));
    } else {
        add(0xF0U | (code >> 18U));
        add(0x80U | ((code >> 12U) & 0x3FU));
        add(0x80U | ((code >> 6U) & 0x3FU));
        add(0x80U | (code & 0x3FU));
    }
}

// Length of the valid UTF-8 character at the start of `text`; 0 when there is none.
[[nodiscard]] std::size_t characterLength(std::string_view text) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const auto first = byte(0);
    std::size_t length = 0;
    if (first < 0x80) {
        return 1;
    }
    if (first >= 0xC2 && first < 0xE0) {
        length = 2;
    } else if (first >= 0xE0 && first < 0xF0) {
        length = 3;
    } else if (first >= 0xF0 && first < 0xF5) {
        length = 4;
    }
    if (length == 0 || text.size() < length) {
        return 0;
    }
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xC0U) != 0x80U) {
            return 0;
        }
    }
    // Overlong forms, surrogates and codes above U+10FFFF.
    const auto second = byte(1);
    const bool wrong = (first == 0xE0 && second < 0xA0) || (first == 0xED && second > 0x9F) ||
                       (first == 0xF0 && second < 0x90) || (first == 0xF4 && second > 0x8F);
    return wrong ? 0 : length;
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    [[nodiscard]] std::expected<Value, Error> document() {
        std::optional<Value> result = value(0);
        skipSpace();
        if (!result || at_ != text_.size()) {
            return makeError(ErrorCode::ParseError,
                             std::format("Invalid JSON at character {}", at_));
        }
        return std::move(*result);
    }

private:
    void skipSpace() { at_ = std::min(text_.find_first_not_of(" \t\r\n", at_), text_.size()); }
    [[nodiscard]] bool take(char c) {
        if (at_ < text_.size() && text_[at_] == c) {
            ++at_;
            return true;
        }
        return false;
    }
    [[nodiscard]] bool take(std::string_view word) {
        if (!text_.substr(at_).starts_with(word)) {
            return false;
        }
        at_ += word.size();
        return true;
    }

    // NOLINTNEXTLINE(misc-no-recursion): limited by kDeepest
    [[nodiscard]] std::optional<Value> value(int depth) {
        skipSpace();
        if (depth > kDeepest || at_ == text_.size()) {
            return std::nullopt;
        }
        if (take('{')) {
            return object(depth);
        }
        if (take('[')) {
            return array(depth);
        }
        if (take('"')) {
            return string().transform([](std::string s) { return Value{std::move(s)}; });
        }
        if (take("true")) {
            return Value{true};
        }
        if (take("false")) {
            return Value{false};
        }
        if (take("null")) {
            return Value{};
        }
        return number();
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::optional<Value> array(int depth) {
        Array items;
        skipSpace();
        if (take(']')) {
            return Value{std::move(items)};
        }
        while (true) {
            auto item = value(depth + 1);
            if (!item) {
                return std::nullopt;
            }
            items.push_back(std::move(*item));
            skipSpace();
            if (take(']')) {
                return Value{std::move(items)};
            }
            if (!take(',')) {
                return std::nullopt;
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::optional<Value> object(int depth) {
        Object members;
        skipSpace();
        if (take('}')) {
            return Value{std::move(members)};
        }
        while (true) {
            skipSpace();
            if (!take('"')) {
                return std::nullopt;
            }
            auto name = string();
            skipSpace();
            if (!name || !take(':')) {
                return std::nullopt;
            }
            auto item = value(depth + 1);
            if (!item) {
                return std::nullopt;
            }
            members.emplace_back(std::move(*name), std::move(*item));
            skipSpace();
            if (take('}')) {
                return Value{std::move(members)};
            }
            if (!take(',')) {
                return std::nullopt;
            }
        }
    }

    [[nodiscard]] std::optional<Value> number() {
        // from_chars also accepts "inf", "nan", "01" and "1.", which JSON does not have.
        std::string_view rest = text_.substr(at_);
        const std::string_view digits = rest.starts_with('-') ? rest.substr(1) : rest;
        const auto isDigit = [&](std::size_t i) {
            return i < digits.size() && digits[i] >= '0' && digits[i] <= '9';
        };
        if (!isDigit(0) || (digits[0] == '0' && isDigit(1))) {
            return std::nullopt;
        }
        double result = 0.0;
        const char* const begin = rest.data();
        const auto [end, error] = std::from_chars(begin, begin + rest.size(), result);
        if (error != std::errc{} || *(end - 1) == '.') {
            return std::nullopt;
        }
        at_ += static_cast<std::size_t>(end - begin);
        return Value{result};
    }

    [[nodiscard]] std::optional<std::uint32_t> hex4() {
        const std::string_view digits = text_.substr(at_, 4);
        std::uint32_t code = 0;
        const char* const begin = digits.data();
        const auto [end, error] = std::from_chars(begin, begin + digits.size(), code, 16);
        if (digits.size() != 4 || error != std::errc{} || end != begin + 4) {
            return std::nullopt;
        }
        at_ += 4;
        return code;
    }

    // After `\u`. A surrogate without its partner becomes the replacement character.
    [[nodiscard]] bool unicodeEscape(std::string& out) {
        const auto code = hex4();
        if (!code) {
            return false;
        }
        if (*code < 0xD800 || *code > 0xDFFF) {
            appendUtf8(out, *code);
            return true;
        }
        const std::size_t next = at_;
        if (*code < 0xDC00 && take("\\u")) {
            if (const auto low = hex4(); low && *low >= 0xDC00 && *low <= 0xDFFF) {
                appendUtf8(out, 0x10000 + ((*code - 0xD800) << 10U) + (*low - 0xDC00));
                return true;
            }
            at_ = next;
        }
        out += kReplacement;
        return true;
    }

    // After the opening quote.
    [[nodiscard]] std::optional<std::string> string() {
        std::string out;
        while (at_ < text_.size()) {
            const char c = text_[at_++];
            if (c == '"') {
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                return std::nullopt;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ == text_.size()) {
                return std::nullopt;
            }
            constexpr std::string_view kEscapes = "\"\\/bfnrt";
            constexpr std::string_view kMeaning = "\"\\/\b\f\n\r\t";
            const char escape = text_[at_++];
            if (const auto known = kEscapes.find(escape); known != std::string_view::npos) {
                out += kMeaning[known];
            } else if (escape != 'u' || !unicodeEscape(out)) {
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    std::string_view text_;
    std::size_t at_{0};
};

// NOLINTNEXTLINE(misc-no-recursion): as deep as the value
void append(std::string& out, const Value& value) {
    if (const auto* text = value.string(); text != nullptr) {
        out += quote(*text);
    } else if (const auto* number = value.number(); number != nullptr) {
        out += std::isfinite(*number) ? std::format("{}", *number == 0.0 ? 0.0 : *number) : "null";
    } else if (const auto* boolean = value.boolean(); boolean != nullptr) {
        out += *boolean ? "true" : "false";
    } else if (const auto* items = value.array(); items != nullptr) {
        out += '[';
        for (std::size_t i = 0; i < items->size(); ++i) {
            out += i == 0 ? "" : ",";
            append(out, (*items)[i]);
        }
        out += ']';
    } else if (const auto* members = value.object(); members != nullptr) {
        out += '{';
        for (std::size_t i = 0; i < members->size(); ++i) {
            out += i == 0 ? "" : ",";
            out += quote((*members)[i].first) + ":";
            append(out, (*members)[i].second);
        }
        out += '}';
    } else {
        out += "null";
    }
}

}  // namespace

std::string format(const Value& value) {
    std::string out;
    append(out, value);
    return out;
}

const Value* Value::find(std::string_view name) const noexcept {
    if (const Object* members = object(); members != nullptr) {
        for (const Member& member : *members) {
            if (member.first == name) {
                return &member.second;
            }
        }
    }
    return nullptr;
}

std::expected<Value, Error> parse(std::string_view text) {
    return Parser{text}.document();
}

std::string quote(std::string_view text) {
    std::string out = "\"";
    while (!text.empty()) {
        const char c = text.front();
        const std::size_t length = characterLength(text);
        if (length == 0) {
            out += kReplacement;
        } else if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            out += std::format("\\u{:04x}", static_cast<unsigned>(c));
        } else {
            out += text.substr(0, length);
        }
        text.remove_prefix(std::max<std::size_t>(length, 1));
    }
    out += '"';
    return out;
}

}  // namespace rtx::core::json
