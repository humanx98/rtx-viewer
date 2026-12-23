#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace rtx::claude {

// One message to Claude. It may use the tools of the MCP server at `port` and nothing else.
struct Question {
    std::string text;
    std::string instructions;  // about the tools
    std::string model;
    std::string conversation;  // UUID
    bool begins{true};         // the first message of the conversation
    std::uint16_t port{0};
    std::string key;
};

// Claude, answering one message at a time. All functions return at once; results come through
// takeEvent().
class Agent {
public:
    struct LoginChecked {
        std::string plan;  // "max"
    };
    struct Started {
        std::string model;  // the full name
    };
    // The text that Claude writes at present, as far as it is known. It may be only a remark
    // between two calls; Answered has the answer.
    struct Text {
        std::string text;
    };
    struct Retrying {};  // Claude cannot be reached at the moment
    struct Answered {
        std::string text;
        double seconds{0.0};
    };
    enum class Problem : std::uint8_t {
        NotInstalled,
        NotSignedIn,
        UnknownConversation,  // it can be begun again
        Other,
    };
    struct Failed {
        Problem problem{Problem::Other};
        std::string message;  // for the user
    };
    // Every question ends with Answered or Failed, unless cancel() was called.
    using Event = std::variant<LoginChecked, Started, Text, Retrying, Answered, Failed>;

    Agent() = default;
    Agent(const Agent&) = delete;
    Agent& operator=(const Agent&) = delete;
    Agent(Agent&&) = delete;
    Agent& operator=(Agent&&) = delete;
    virtual ~Agent() = default;

    // Replaces a question that is not answered yet.
    virtual void ask(Question question) = 0;
    // Gives up the present question; no event follows for it.
    virtual void cancel() = 0;
    // The next question checks the login again.
    virtual void forgetLogin() = 0;
    [[nodiscard]] virtual std::optional<Event> takeEvent() = 0;
};

}  // namespace rtx::claude
