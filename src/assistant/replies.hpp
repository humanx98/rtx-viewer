#pragma once

#include "assistant/commands.hpp"
#include "assistant/reply.hpp"
#include "assistant/simple_mode.hpp"
#include "core/error.hpp"
#include "mcp/scene_tools.hpp"
#include "operations/scene_operations.hpp"

#include <span>
#include <string>
#include <vector>

namespace rtx::assistant {

// Answers of the chat: results of operations as text and tables.
[[nodiscard]] Reply describe(const operations::Outcome& outcome, View view);
[[nodiscard]] Reply describe(const HelpCommand& help);
[[nodiscard]] Reply failure(std::string problem);

// The command with its result.
[[nodiscard]] Reply describe(const operations::Step& step);
// What a sentence did: every command with its result. `skipped`: not tried after a failure.
[[nodiscard]] Reply describe(const std::vector<operations::Step>& steps,
                             std::span<const operations::Operation> skipped);
// A call of a tool; it must have steps. Of a long list only the first commands are shown.
[[nodiscard]] Reply describe(const mcp::Finished& finished);
// `allNamesKnown`: the model was told every name of the scene.
[[nodiscard]] Reply describe(Refusal refusal, bool allNamesKnown);

}  // namespace rtx::assistant
