#pragma once

#include "assistant/reply.hpp"
#include "claude/agent.hpp"
#include "mcp/scene_tools.hpp"
#include "mcp/server.hpp"
#include "operations/scene_operations.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::assistant {

// The conversation with Claude: passes messages on and carries out what Claude calls. Runs on the
// UI thread and never waits.
class ClaudeChat {
public:
    using Answer = std::function<void(Reply)>;
    enum class State : std::uint8_t {
        Idle,
        Waiting,   // for operations that were asked for before
        Starting,  // the process
        Thinking,
        Working,  // in the scene
    };

    // Everything given here must outlive this object, also what `answer` uses.
    ClaudeChat(operations::SceneOperations& operations, mcp::SceneTools& tools,
               std::unique_ptr<claude::Agent> agent, Answer answer);

    // Why a message cannot be taken now; nothing: run() may be called.
    [[nodiscard]] std::optional<std::string> refusal(std::string_view message) const;
    // The answers come later, never from this call: the changes one by one, then the text.
    void run(std::string_view message, std::string_view model);
    // Ends the process. An operation that has begun is still finished.
    void stop();
    // Call once per frame.
    void update();

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool busy() const noexcept { return state_ != State::Idle; }
    // Since the message was sent.
    [[nodiscard]] double seconds() const;
    [[nodiscard]] bool retrying() const noexcept { return retrying_; }
    // The number of the present or last message, as in Reply::turn.
    [[nodiscard]] std::uint64_t turn() const noexcept { return number_; }
    // What Claude is writing at the moment.
    [[nodiscard]] const std::string& text() const noexcept { return text_; }

    // Known after the first message; may be empty.
    [[nodiscard]] const std::string& plan() const noexcept { return plan_; }
    [[nodiscard]] const std::string& answeredBy() const noexcept { return answeredBy_; }

    // The rest is ignored while busy.
    void newConversation();
    void forgetLogin();
    // Another assistant was chosen: the server for Claude ends.
    void close();

private:
    void ask();
    [[nodiscard]] std::string withScene();
    void takeCalls();
    void finishedCall(std::uint64_t message, const std::string& tool,
                      const mcp::Finished& finished);
    void answered(const claude::Agent::Answered& answer);
    void failed(const claude::Agent::Failed& problem);
    void finish(Reply reply);

    operations::SceneOperations* operations_;
    mcp::SceneTools* tools_;
    std::unique_ptr<claude::Agent> agent_;
    Answer answer_;
    std::unique_ptr<mcp::Server> server_;

    State state_{State::Idle};
    std::chrono::steady_clock::time_point since_;
    std::string message_;
    std::string model_;
    std::uint64_t number_{0};  // of the message; tells late results from present ones
    scene::UndoGroup group_{0};
    std::size_t running_{0};  // calls
    std::size_t changes_{0};
    bool undid_{false};               // Claude has used undo
    std::vector<std::string> looks_;  // what was read, as commands
    std::string text_;
    bool retrying_{false};

    std::string conversation_;  // UUID; empty: none yet
    bool begun_{false};         // Claude Code knows it
    std::string knownScene_;    // to Claude; empty: tell it again
    std::string plan_;
    std::string answeredBy_;
};

}  // namespace rtx::assistant
