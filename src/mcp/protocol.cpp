#include "mcp/protocol.hpp"

#include "core/base64.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <utility>

namespace rtx::mcp {

namespace {

namespace json = core::json;

// The newest first. All of them are the same for a server that only has tools.
constexpr std::array<std::string_view, 3> kVersions = {"2025-11-25", "2025-06-18", "2025-03-26"};

[[nodiscard]] core::HttpResponse status(int code) {
    return {.status = code, .body = {}};
}

[[nodiscard]] json::Value text(std::string_view value) {
    return json::Value{std::string{value}};
}

[[nodiscard]] core::HttpResponse success(const json::Value& id, json::Object result) {
    return {
        .status = 200,
        .body = json::format(json::Value{json::Object{
            {"jsonrpc", text("2.0")}, {"id", id}, {"result", json::Value{std::move(result)}}}})};
}

[[nodiscard]] core::HttpResponse failure(const json::Value& id, int httpStatus, int code,
                                         std::string_view message) {
    json::Object error{{"code", json::Value{static_cast<double>(code)}},
                       {"message", text(message)}};
    return {.status = httpStatus,
            .body = json::format(json::Value{json::Object{
                {"jsonrpc", text("2.0")}, {"id", id}, {"error", json::Value{std::move(error)}}}})};
}

// Takes the same time wherever the first difference is.
[[nodiscard]] bool sameKey(std::string_view a, std::string_view b) {
    if (a.size() != b.size() || b.empty()) {
        return false;
    }
    unsigned difference = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        difference |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    }
    return difference == 0;
}

[[nodiscard]] core::HttpResponse initialize(const ServerInfo& info, const json::Value& id,
                                            const json::Value* params) {
    const json::Value* const wanted = params != nullptr ? params->find("protocolVersion") : nullptr;
    std::string_view version = kVersions.front();
    if (wanted != nullptr && wanted->string() != nullptr &&
        std::ranges::contains(kVersions, std::string_view{*wanted->string()})) {
        version = *wanted->string();
    }
    json::Object result{
        {"protocolVersion", text(version)},
        {"capabilities", json::Value{json::Object{{"tools", json::Value{json::Object{}}}}}},
        {"serverInfo", json::Value{json::Object{{"name", text("rtx-viewer")},
                                                {"title", text("RTX viewer")},
                                                {"version", text("1.0.0")}}}},
    };
    if (!info.instructions.empty()) {
        result.emplace_back("instructions", text(info.instructions));
    }
    return success(id, std::move(result));
}

[[nodiscard]] core::HttpResponse listTools(const ServerInfo& info, const json::Value& id) {
    json::Array tools;
    for (const ToolInfo& tool : info.tools) {
        auto schema = json::parse(tool.parameters);
        json::Object hints{{"readOnlyHint", json::Value{tool.readOnly}},
                           {"destructiveHint", json::Value{tool.destructive}},
                           {"openWorldHint", json::Value{false}}};
        tools.emplace_back(json::Object{{"name", text(tool.name)},
                                        {"title", text(tool.title)},
                                        {"description", text(tool.description)},
                                        {"inputSchema", std::move(schema).value_or(json::Value{})},
                                        {"annotations", json::Value{std::move(hints)}}});
    }
    return success(id, {{"tools", json::Value{std::move(tools)}}});
}

}  // namespace

std::optional<core::HttpResponse> refuse(const core::HttpCall& call, std::uint16_t port,
                                         std::string_view key) {
    if (call.path != "/mcp") {
        return status(404);
    }
    // A browser always names the origin of a POST; Claude Code never does. The host is wrong when a
    // web page reaches this computer through a name of its own.
    if (call.origin || (call.host != std::format("127.0.0.1:{}", port) &&
                        call.host != std::format("localhost:{}", port))) {
        return status(403);
    }
    if (call.method != "POST") {
        return status(405);  // no stream of the server, no session to end
    }
    if (!sameKey(call.key, key)) {
        return status(401);
    }
    return std::nullopt;
}

std::variant<core::HttpResponse, CallRequest> handleMessage(const ServerInfo& info,
                                                            std::string_view body) {
    const auto message = json::parse(body);
    if (!message) {
        return failure(json::Value{}, 400, -32700, "Parse error");
    }
    if (message->object() == nullptr) {
        return failure(json::Value{}, 400, -32600, "Invalid request");
    }
    const json::Value* const id = message->find("id");
    const json::Value* const method = message->find("method");
    if (id == nullptr || method == nullptr) {
        return status(202);  // a notification, or an answer to a question that was never asked
    }
    if (method->string() == nullptr) {
        return failure(*id, 400, -32600, "Invalid request");
    }
    const std::string& name = *method->string();
    const json::Value* const params = message->find("params");
    if (name == "initialize") {
        return initialize(info, *id, params);
    }
    if (name == "ping") {
        return success(*id, {});
    }
    if (name == "tools/list") {
        return listTools(info, *id);
    }
    if (name != "tools/call") {
        return failure(*id, 200, -32601, "Method not found");
    }
    const json::Value* const tool = params != nullptr ? params->find("name") : nullptr;
    if (tool == nullptr || tool->string() == nullptr ||
        !std::ranges::contains(info.tools, std::string_view{*tool->string()}, &ToolInfo::name)) {
        return failure(*id, 200, -32602, "Unknown tool");
    }
    const json::Value* const arguments = params->find("arguments");
    return CallRequest{
        .id = *id,
        .call = {.name = *tool->string(),
                 .arguments = arguments != nullptr ? *arguments : json::Value{json::Object{}}}};
}

core::HttpResponse formatResult(const core::json::Value& id, const ToolResult& result) {
    json::Array content;
    if (!result.png.empty()) {
        content.emplace_back(json::Object{{"type", text("image")},
                                          {"data", json::Value{core::base64(result.png)}},
                                          {"mimeType", text("image/png")}});
    }
    content.emplace_back(json::Object{{"type", text("text")}, {"text", text(result.text)}});
    return success(
        id, {{"content", json::Value{std::move(content)}}, {"isError", json::Value{result.error}}});
}

}  // namespace rtx::mcp
