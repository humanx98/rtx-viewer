#pragma once

#include "core/error.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// The part of JSON (RFC 8259) that talking to local programs needs.
namespace rtx::core::json {

class Value;
using Array = std::vector<Value>;
using Member = std::pair<std::string, Value>;
using Object = std::vector<Member>;  // in the order of the text

class Value {
public:
    using Data = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Value() = default;
    explicit Value(Data data) : data_(std::move(data)) {}

    [[nodiscard]] bool isNull() const noexcept {
        return std::holds_alternative<std::nullptr_t>(data_);
    }
    // Null when the value has another type.
    [[nodiscard]] const double* number() const noexcept { return std::get_if<double>(&data_); }
    [[nodiscard]] const std::string* string() const noexcept {
        return std::get_if<std::string>(&data_);
    }
    [[nodiscard]] const Array* array() const noexcept { return std::get_if<Array>(&data_); }
    [[nodiscard]] const Object* object() const noexcept { return std::get_if<Object>(&data_); }
    [[nodiscard]] const bool* boolean() const noexcept { return std::get_if<bool>(&data_); }

    // The member with this name; null when there is none or this is not an object.
    [[nodiscard]] const Value* find(std::string_view name) const noexcept;

private:
    Data data_{nullptr};
};

// Parses one document. Refuses anything after it and more than 64 levels.
[[nodiscard]] std::expected<Value, Error> parse(std::string_view text);

// The text of a value, in one line. Numbers that are not finite become null.
[[nodiscard]] std::string format(const Value& value);

// `text` as a JSON string with its quotes. Bytes that are not UTF-8 become U+FFFD.
[[nodiscard]] std::string quote(std::string_view text);

}  // namespace rtx::core::json
