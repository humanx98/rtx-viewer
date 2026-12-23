#pragma once

#include "core/compute_device.hpp"
#include "core/error.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace rtx::language {

// Which model runs where.
struct Engine {
    std::filesystem::path server;     // the program llama-server
    std::filesystem::path modelFile;  // GGUF
    core::ComputeDevice device;

    [[nodiscard]] bool operator==(const Engine&) const = default;
};

struct Turn {
    enum class Role : std::uint8_t { System, User, Assistant };
    Role role{Role::User};
    std::string text;
};

// The whole conversation that the model sees. Simple mode has one instruction and one message; more
// turns are possible.
struct Question {
    Engine engine;
    std::vector<Turn> turns;
    std::string schema;      // JSON schema of the answer; empty: free text
    int longestAnswer{700};  // in tokens
};

// A language model that is loaded when it is first needed and released after a time without use.
// All functions return at once; results come through takeEvent().
class LanguageModel {
public:
    struct LoadStarted {};
    struct Loaded {
        std::string device;
        double seconds{0.0};
        std::string fallbackReason;  // why the CPU is used instead of the wanted GPU; may be empty
    };
    struct Answered {
        std::string text;
        double seconds{0.0};
        int promptTokens{0};  // read for this question; the rest was still known
        int answerTokens{0};
    };
    // Loading or answering failed. The next question starts again from the beginning.
    struct Failed {
        core::Error error;
    };
    struct Released {};  // its memory is free
    // Every question ends with Answered or Failed, unless cancel() was called.
    using Event = std::variant<LoadStarted, Loaded, Answered, Failed, Released>;

    LanguageModel() = default;
    LanguageModel(const LanguageModel&) = delete;
    LanguageModel& operator=(const LanguageModel&) = delete;
    LanguageModel(LanguageModel&&) = delete;
    LanguageModel& operator=(LanguageModel&&) = delete;
    virtual ~LanguageModel() = default;

    // One question at a time: replaces one that is not answered yet.
    virtual void ask(Question question) = 0;
    // Gives up the present question; no event follows for it.
    virtual void cancel() = 0;
    // Frees the memory as soon as no question is being answered.
    virtual void release() = 0;
    [[nodiscard]] virtual std::optional<Event> takeEvent() = 0;
};

}  // namespace rtx::language
