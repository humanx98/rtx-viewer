#pragma once

#include "core/json.hpp"
#include "core/local_http.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

// The Model Context Protocol over HTTP as text and data
// (specs/012-claude-assistant/contracts/mcp-tools.md).
namespace rtx::mcp {

struct ToolInfo {
    std::string_view name;
    std::string_view title;
    std::string_view description;
    std::string_view parameters;  // JSON schema
    bool readOnly{false};
    bool destructive{false};
};

struct ServerInfo {
    std::string_view instructions;  // for the model that uses the tools; may be empty
    std::span<const ToolInfo> tools;
};

struct ToolCall {
    std::string name;
    core::json::Value arguments;
};

struct ToolResult {
    std::string text;
    std::string png;  // the bytes of a picture; may be empty
    bool error{false};
};

// The answer for a request that must not be looked at: wrong path, from a web page, for another
// host, without the key, not a POST.
[[nodiscard]] std::optional<core::HttpResponse> refuse(const core::HttpCall& call,
                                                       std::uint16_t port, std::string_view key);

// A call of a known tool, to be answered with formatResult().
struct CallRequest {
    core::json::Value id;
    ToolCall call;
};
[[nodiscard]] std::variant<core::HttpResponse, CallRequest> handleMessage(const ServerInfo& info,
                                                                          std::string_view body);
[[nodiscard]] core::HttpResponse formatResult(const core::json::Value& id,
                                              const ToolResult& result);

}  // namespace rtx::mcp
