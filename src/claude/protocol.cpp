#include "claude/protocol.hpp"

#include "core/json.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <utility>

// prompts/*.txt (cmake/EmbedText.cmake).
namespace rtx::embedded {
extern const std::string_view kClaudePrompt;
}  // namespace rtx::embedded

namespace rtx::claude {

namespace {

namespace json = core::json;

[[nodiscard]] std::string textOf(const json::Value* value, std::string_view name) {
    const json::Value* const found = value != nullptr ? value->find(name) : nullptr;
    return found != nullptr && found->string() != nullptr ? *found->string() : "";
}

[[nodiscard]] bool isTrue(const json::Value* value, std::string_view name) {
    const json::Value* const found = value != nullptr ? value->find(name) : nullptr;
    return found != nullptr && found->boolean() != nullptr && *found->boolean();
}

[[nodiscard]] Begun parseBegun(const json::Value& line) {
    Begun begun{.model = textOf(&line, "model"), .problem = {}};
    const json::Value* const tools = line.find("tools");
    if (tools == nullptr || tools->array() == nullptr) {
        begun.problem = "Claude Code did not say which tools it has";
        return begun;
    }
    for (const json::Value& tool : *tools->array()) {
        const std::string name = tool.string() != nullptr ? *tool.string() : "";
        if (!name.starts_with(kToolPrefix)) {
            begun.problem = std::format("Claude Code offers Claude the tool '{}', which does not "
                                        "belong to the viewer",
                                        name);
            return begun;
        }
    }
    if (tools->array()->empty()) {
        begun.problem = "Claude Code could not connect to the viewer";
    } else if (const std::string key = textOf(&line, "apiKeySource"); key != "none") {
        begun.problem = std::format("Claude Code would use an API key ('{}'), which is paid for "
                                    "separately, instead of the subscription",
                                    key);
    }
    return begun;
}

[[nodiscard]] Line parseStream(const json::Value* event) {
    const std::string type = textOf(event, "type");
    if (type == "content_block_start") {
        if (const json::Value* const block = event->find("content_block");
            textOf(block, "type") == "text") {
            return TextPart{.first = true, .text = textOf(block, "text")};
        }
    } else if (type == "content_block_delta") {
        if (const json::Value* const delta = event->find("delta");
            textOf(delta, "type") == "text_delta") {
            return TextPart{.first = false, .text = textOf(delta, "text")};
        }
    }
    return Ignored{};
}

[[nodiscard]] Line parseAssistant(const json::Value& line) {
    std::string kind = textOf(&line, "error");
    if (kind.empty()) {
        return Ignored{};
    }
    Refused refused{.kind = std::move(kind), .text = {}};
    const json::Value* const message = line.find("message");
    const json::Value* const content = message != nullptr ? message->find("content") : nullptr;
    if (content != nullptr && content->array() != nullptr) {
        for (const json::Value& block : *content->array()) {
            refused.text += textOf(&block, "text");
        }
    }
    return refused;
}

[[nodiscard]] Line parseLimit(const json::Value* info) {
    LimitNotice notice{.paidUsage = isTrue(info, "isUsingOverage"), .resetsAt = {}};
    if (const json::Value* const time = info != nullptr ? info->find("resetsAt") : nullptr;
        time != nullptr && time->number() != nullptr && *time->number() > 0.0 &&
        *time->number() < 1.0e11) {
        notice.resetsAt = static_cast<std::int64_t>(*time->number());
    }
    return notice;
}

[[nodiscard]] std::string localTime(std::int64_t unixTime) {
    const std::chrono::sys_seconds time{std::chrono::seconds{unixTime}};
    try {
        return std::format("{:%d.%m %H:%M}",
                           std::chrono::zoned_time{std::chrono::current_zone(), time});
    } catch (const std::exception&) {  // no time zone data on this system
        return std::format("{:%d.%m %H:%M} UTC", time);
    }
}

constexpr std::string_view kSignIn =
    "Open a terminal, run claude, sign in with /login and send the message again. Or choose the "
    "local model in Controls, Voice and Claude.";

}  // namespace

std::vector<std::string> arguments(const Question& question) {
    const json::Value servers{json::Object{
        {"mcpServers",
         json::Value{json::Object{
             {"viewer",
              json::Value{json::Object{
                  {"type", json::Value{std::string{"http"}}},
                  {"url", json::Value{std::format("http://127.0.0.1:{}/mcp", question.port)}},
                  {"headers",
                   json::Value{json::Object{
                       {"Authorization",
                        // Claude Code puts the value in; other programs can read a command line.
                        json::Value{std::format("Bearer ${{{}}}", kKeyVariable)}}}}}}}}}}}}};
    return {"-p", "--output-format", "stream-json", "--verbose", "--include-partial-messages",
            "--model", question.model, "--effort", "low", "--max-turns", "40",
            // Only the tools of the viewer.
            "--tools", "", "--strict-mcp-config", "--mcp-config", json::format(servers),
            "--setting-sources", "", "--restricted", "--permission-mode", "dontAsk",
            "--allowedTools", std::format("{}*", kToolPrefix), "--disable-slash-commands",
            "--no-chrome", "--system-prompt",
            std::format("{}\n{}", embedded::kClaudePrompt, question.instructions),
            question.begins ? "--session-id" : "--resume", question.conversation};
}

std::vector<std::string> childEnvironment(std::vector<std::string> variables,
                                          std::string_view key) {
    std::erase_if(variables, [](const std::string& variable) {
        std::string name = variable.substr(0, variable.find('='));
        std::ranges::transform(name, name.begin(), [](char c) {
            return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        });
        return (name.starts_with("ANTHROPIC") || name.starts_with("CLAUDE") ||
                name == "AWS_BEARER_TOKEN_BEDROCK" || name == kKeyVariable) &&
               name != "CLAUDE_CONFIG_DIR";
    });
    for (const std::string_view fixed :
         {"CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC=1", "DISABLE_AUTOUPDATER=1",
          "CLAUDE_CODE_DISABLE_CLAUDE_MDS=1", "CLAUDE_CODE_DISABLE_AUTO_MEMORY=1",
          "CLAUDE_CODE_MAX_RETRIES=3", "ENABLE_TOOL_SEARCH=false"}) {
        variables.emplace_back(fixed);
    }
    variables.push_back(std::format("{}={}", kKeyVariable, key));
    return variables;
}

std::variant<std::string, Agent::Failed> parseLogin(std::string_view output) {
    const auto status = json::parse(output);
    if (!status || status->find("loggedIn") == nullptr) {
        return Agent::Failed{.problem = Agent::Problem::Other,
                             .message = "Claude Code does not tell whether you are signed in; it "
                                        "may be too old. Update it with: claude update"};
    }
    if (!isTrue(&*status, "loggedIn")) {
        return Agent::Failed{.problem = Agent::Problem::NotSignedIn,
                             .message = std::format("Claude Code is not signed in. {}", kSignIn)};
    }
    if (textOf(&*status, "authMethod") != "claude.ai" ||
        textOf(&*status, "apiProvider") != "firstParty") {
        return Agent::Failed{
            .problem = Agent::Problem::NotSignedIn,
            .message = std::format("Claude Code is not signed in with a Claude subscription but "
                                   "with '{}'. The viewer uses only the subscription. {}",
                                   textOf(&*status, "authMethod"), kSignIn)};
    }
    return textOf(&*status, "subscriptionType");
}

Line parseLine(std::string_view text) {
    const auto line = json::parse(text);
    if (!line) {
        return Ignored{};
    }
    const std::string type = textOf(&*line, "type");
    const std::string subtype = textOf(&*line, "subtype");
    if (type == "system" && subtype == "init") {
        return parseBegun(*line);
    }
    if (type == "system" && subtype == "api_retry") {
        return RetryNotice{};
    }
    if (type == "stream_event") {
        return parseStream(line->find("event"));
    }
    if (type == "assistant") {
        return parseAssistant(*line);
    }
    if (type == "rate_limit_event") {
        return parseLimit(line->find("rate_limit_info"));
    }
    if (type == "result") {
        return Finished{.error = isTrue(&*line, "is_error") || subtype != "success",
                        .text = textOf(&*line, "result")};
    }
    return Ignored{};
}

Agent::Failed explain(const Ending& ending) {
    const std::string kind = ending.refused ? ending.refused->kind : "";
    const std::string& text =
        ending.refused && !ending.refused->text.empty() ? ending.refused->text : ending.result;
    const auto other = [](std::string message) {
        return Agent::Failed{.problem = Agent::Problem::Other, .message = std::move(message)};
    };
    if (ending.errorOutput.contains("No conversation found")) {
        return {.problem = Agent::Problem::UnknownConversation,
                .message = "Claude Code does not know this conversation any more"};
    }
    if (kind == "authentication_failed" || kind == "oauth_org_not_allowed") {
        return {.problem = Agent::Problem::NotSignedIn,
                .message =
                    std::format("The login of Claude Code is missing or has expired. {}", kSignIn)};
    }
    if (kind == "rate_limit") {
        return other(std::format("The limit of your Claude plan is reached{}. The local model and "
                                 "commands with / still work.",
                                 ending.resetsAt ? std::format("; it is available again on {}",
                                                               localTime(*ending.resetsAt))
                                                 : ""));
    }
    if (kind == "billing_error") {
        return other(std::format("Your Claude plan does not allow this message: {}", text));
    }
    if (kind == "overloaded") {
        return other("Claude is overloaded at the moment. Try again later.");
    }
    if (kind == "model_not_found") {
        return other("Your Claude plan does not have this model. Choose another one in the Claude "
                     "settings.");
    }
    if (ending.retried && (kind == "server_error" || kind == "unknown" || kind.empty())) {
        return other("Claude cannot be reached. Check the internet connection. The local model and "
                     "commands with / work without it.");
    }
    if (!text.empty()) {
        return other(std::format("Claude gave no answer: {}", text));
    }
    constexpr std::size_t kLongest = 300;
    const std::string& output = ending.errorOutput;
    return other(output.empty() ? std::string{"Claude Code ended without an answer"}
                                : std::format("Claude Code ended without an answer: {}",
                                              output.substr(output.size() -
                                                            std::min(output.size(), kLongest))));
}

}  // namespace rtx::claude
