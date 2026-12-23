#pragma once

#include "claude/agent.hpp"

#include <chrono>
#include <filesystem>
#include <memory>

namespace rtx::claude {

struct ClaudeCodeConfig {
    std::filesystem::path program;           // empty: looks for `claude`
    std::filesystem::path workingDirectory;  // empty folder of its own; created when needed
    std::chrono::seconds longestSilence{120};
};

// Claude through the Claude Code that the user has installed and signed in to: one process for each
// message, which ends with the message, with cancel() and with the viewer.
[[nodiscard]] std::unique_ptr<Agent> createClaudeCode(ClaudeCodeConfig config);

}  // namespace rtx::claude
