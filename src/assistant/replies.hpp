#pragma once

#include "assistant/commands.hpp"
#include "assistant/reply.hpp"
#include "core/error.hpp"
#include "operations/scene_operations.hpp"

#include <string>

namespace rtx::assistant {

// Answers of the chat: results of operations as text and tables.
[[nodiscard]] Reply describe(const operations::Outcome& outcome, View view);
[[nodiscard]] Reply describe(const HelpCommand& help);
[[nodiscard]] Reply failure(std::string problem);

// Up to six significant digits, never "-0".
[[nodiscard]] std::string formatNumber(float value);

}  // namespace rtx::assistant
