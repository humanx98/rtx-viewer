#pragma once

#include "claude/agent.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Command line, environment and output of Claude Code as text and data
// (specs/012-claude-assistant/contracts/claude-code.md).
namespace rtx::claude {

// Name of the environment variable with the key of the MCP server.
inline constexpr std::string_view kKeyVariable = "RTX_VIEWER_MCP_KEY";
// What the names of all allowed tools begin with.
inline constexpr std::string_view kToolPrefix = "mcp__viewer__";

[[nodiscard]] std::vector<std::string> arguments(const Question& question);
// The environment of the viewer without everything that could choose another account, another way
// of paying or other rules, and with what the process needs.
[[nodiscard]] std::vector<std::string> childEnvironment(std::vector<std::string> variables,
                                                        std::string_view key);

// The answer of `claude auth status`: the plan, or why the login cannot be used.
[[nodiscard]] std::variant<std::string, Agent::Failed> parseLogin(std::string_view output);

// --- Lines of the output ---

struct Begun {
    std::string model;
    std::string problem;  // not empty: the process must be ended at once
};
struct TextPart {
    bool first{false};  // of a new text
    std::string text;
};
struct RetryNotice {};
struct LimitNotice {
    bool paidUsage{false};                 // beyond the subscription
    std::optional<std::int64_t> resetsAt;  // Unix time
};
struct Refused {  // why there will be no answer
    std::string kind;
    std::string text;
};
struct Finished {
    bool error{false};
    std::string text;
};
struct Ignored {};
using Line = std::variant<Ignored, Begun, TextPart, RetryNotice, LimitNotice, Refused, Finished>;
[[nodiscard]] Line parseLine(std::string_view text);

// What is known when the process ends without an answer.
struct Ending {
    std::optional<Refused> refused;
    std::optional<std::int64_t> resetsAt;
    bool retried{false};      // Claude was not reached at least once
    std::string result;       // text of Finished
    std::string errorOutput;  // what the program printed for people
};
[[nodiscard]] Agent::Failed explain(const Ending& ending);

}  // namespace rtx::claude
