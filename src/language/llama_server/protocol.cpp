#include "language/llama_server/protocol.hpp"

#include "core/json.hpp"

#include <array>
#include <cstddef>
#include <format>
#include <utility>

namespace rtx::language::llama_server {

namespace {

// Instructions, a scene of the largest size and the answer; the memory grows with it.
constexpr int kContextTokens = 4096;

[[nodiscard]] std::string_view roleName(Turn::Role role) {
    switch (role) {
    case Turn::Role::System:
        return "system";
    case Turn::Role::Assistant:
        return "assistant";
    case Turn::Role::User:
        break;
    }
    return "user";
}

[[nodiscard]] std::unexpected<core::Error> failure(std::string message) {
    return core::makeError(core::ErrorCode::Language, std::move(message));
}

[[nodiscard]] int count(const core::json::Value* timings, std::string_view name) {
    const auto* value = timings == nullptr ? nullptr : timings->find(name);
    const double* number = value == nullptr ? nullptr : value->number();
    return number == nullptr ? 0 : static_cast<int>(*number);
}

}  // namespace

std::vector<std::string> serverArguments(const std::filesystem::path& modelFile,
                                         std::string_view device, std::uint16_t port,
                                         std::string_view key) {
    std::vector<std::string> arguments{
        "--model",
        modelFile.string(),
        "--ctx-size",
        std::to_string(kContextTokens),
        "--parallel",
        "1",
        "--host",
        "127.0.0.1",
        "--port",
        std::to_string(port),
        "--api-key",
        std::string{key},
        "--no-ui",
        "--offline",
        "--no-mmproj",
        // Thinking makes a short answer many times slower.
        "--reasoning",
        "off",
        // Some models think although they are told not to; this ends it at once.
        "--reasoning-budget",
        "0",
        // Fail instead of silently moving a part of the model to the CPU.
        "--fit",
        "off",
        // No copies of old conversations in RAM.
        "--cache-ram",
        "0",
    };
    if (device.empty()) {
        arguments.insert(arguments.end(), {"--device", "none", "--n-gpu-layers", "0"});
    } else {
        arguments.insert(arguments.end(),
                         {"--device", std::string{device}, "--n-gpu-layers", "all"});
    }
    return arguments;
}

std::optional<std::string> findDevice(std::string_view listing, const core::ComputeDevice& device) {
    // "  Vulkan1: AMD Radeon RX 6800M (12272 MiB, 11474 MiB free)"
    std::vector<std::string> ids;
    std::vector<std::string> names;
    while (!listing.empty()) {
        const std::size_t end = listing.find('\n');
        const std::string_view line = listing.substr(0, end);
        listing = end == std::string_view::npos ? std::string_view{} : listing.substr(end + 1);
        const std::size_t start = line.find_first_not_of(' ');
        const std::size_t colon = line.find(": ");
        const std::size_t memory = line.rfind(" (");
        if (!line.starts_with("  ") || colon == std::string_view::npos ||
            memory == std::string_view::npos || start >= colon || memory < colon + 2) {
            continue;
        }
        ids.emplace_back(line.substr(start, colon - start));
        names.emplace_back(line.substr(colon + 2, memory - colon - 2));
    }
    return core::matchGpu(device, names).transform([&](std::size_t i) { return ids[i]; });
}

std::string formatQuestion(const Question& question) {
    std::string body = R"({"messages":[)";
    for (std::size_t i = 0; i < question.turns.size(); ++i) {
        const Turn& turn = question.turns[i];
        body += std::format(R"({}{{"role":"{}","content":{}}})", i == 0 ? "" : ",",
                            roleName(turn.role), core::json::quote(turn.text));
    }
    // Temperature 0: the same question gets the same answer.
    body += std::format(R"(],"temperature":0,"max_tokens":{},"cache_prompt":true)",
                        question.longestAnswer);
    if (!question.schema.empty()) {
        body +=
            R"(,"response_format":{"type":"json_schema","json_schema":{"name":"answer","schema":)";
        body += question.schema;
        body += "}}";
    }
    return body + "}";
}

std::expected<LanguageModel::Answered, core::Error> parseAnswer(int status, std::string_view body) {
    const auto reply = core::json::parse(body);
    if (status != 200) {
        const auto* error = reply ? reply->find("error") : nullptr;
        const auto* message = error == nullptr ? nullptr : error->find("message");
        const std::string* text = message == nullptr ? nullptr : message->string();
        return failure(std::format("The language model refused the message ({}{}{})", status,
                                   text == nullptr ? "" : ": ", text == nullptr ? "" : *text));
    }
    const auto* choices = reply ? reply->find("choices") : nullptr;
    const auto* list = choices == nullptr ? nullptr : choices->array();
    if (list == nullptr || list->empty()) {
        return failure("The language model gave no answer");
    }
    const auto* reason = list->front().find("finish_reason");
    if (reason != nullptr && reason->string() != nullptr && *reason->string() == "length") {
        return failure("The answer of the language model became too long and was cut off");
    }
    const auto* message = list->front().find("message");
    const auto* content = message == nullptr ? nullptr : message->find("content");
    if (content == nullptr || content->string() == nullptr) {
        return failure("The language model gave no answer");
    }
    const auto* timings = reply->find("timings");
    return LanguageModel::Answered{.text = *content->string(),
                                   .seconds = 0.0,
                                   .promptTokens = count(timings, "prompt_n"),
                                   .answerTokens = count(timings, "predicted_n")};
}

StartProblem explainStart(std::string_view output) {
    const auto says = [&](auto... words) { return (output.contains(words) || ...); };
    using Kind = StartProblem::Kind;
    if (says("couldn't bind")) {
        return {.kind = Kind::PortTaken, .message = "another program took the network port"};
    }
    if (says("ErrorOutOfDeviceMemory", "ErrorOutOfHostMemory", "failed to allocate",
             "unable to allocate", "bad_alloc")) {
        return {.kind = Kind::NoMemory, .message = "there is not enough free memory"};
    }
    if (says("invalid magic", "corrupted or incomplete", "error loading model",
             "failed to load model")) {
        return {.kind = Kind::BadModel,
                .message =
                    "the model file is damaged or of a kind that llama-server does not know"};
    }
    return {.kind = Kind::Other, .message = "llama-server ended unexpectedly"};
}

}  // namespace rtx::language::llama_server
