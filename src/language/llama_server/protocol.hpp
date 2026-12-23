#pragma once

#include "core/compute_device.hpp"
#include "core/error.hpp"
#include "language/language_model.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What is said to `llama-server` and what it says, as text; no process and no connection here.
namespace rtx::language::llama_server {

// `device`: a name of the server such as "Vulkan1"; empty: the CPU.
[[nodiscard]] std::vector<std::string> serverArguments(const std::filesystem::path& modelFile,
                                                       std::string_view device, std::uint16_t port,
                                                       std::string_view key);

// The server's name for `device` in the output of `llama-server --list-devices`.
[[nodiscard]] std::optional<std::string> findDevice(std::string_view listing,
                                                    const core::ComputeDevice& device);

// Body of POST /v1/chat/completions, and the answer in its reply.
[[nodiscard]] std::string formatQuestion(const Question& question);
[[nodiscard]] std::expected<LanguageModel::Answered, core::Error>
parseAnswer(int status, std::string_view body);

// Why the server ended while it was starting, from what it printed.
struct StartProblem {
    enum class Kind : std::uint8_t { PortTaken, NoMemory, BadModel, Other };
    Kind kind{Kind::Other};
    std::string message;
};
[[nodiscard]] StartProblem explainStart(std::string_view output);

}  // namespace rtx::language::llama_server
