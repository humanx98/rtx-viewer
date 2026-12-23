#pragma once

#include "core/error.hpp"
#include "core/local_socket.hpp"
#include "mcp/protocol.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace rtx::mcp {

// A call of a tool that waits for the viewer. The client waits on another thread.
class Call {
public:
    explicit Call(ToolCall tool) : tool_(std::move(tool)) {}

    [[nodiscard]] const ToolCall& tool() const noexcept { return tool_; }
    // Call before anything is done for it. False: nobody waits any more, so do nothing.
    [[nodiscard]] bool begin();
    void answer(ToolResult result);

    // For the server: waits for the answer. Without one, tells whether the call was carried out.
    [[nodiscard]] ToolResult wait(const std::stop_token& stop, std::chrono::milliseconds longest);

private:
    ToolCall tool_;
    std::mutex mutex_;
    std::condition_variable_any changed_;
    bool begun_{false};
    bool abandoned_{false};
    std::optional<ToolResult> result_;
};

// An MCP server on 127.0.0.1 that wants `key` with every request. It has threads of its own; calls
// are taken by the thread that owns the scene.
class Server {
public:
    static constexpr std::chrono::seconds kLongestCall{50};  // Claude Code waits for 60 s

    // Port 0: any free one. What `info` refers to must outlive the server.
    [[nodiscard]] static std::expected<std::unique_ptr<Server>, core::Error>
    start(std::uint16_t port, std::string key, ServerInfo info,
          std::chrono::milliseconds longestCall = kLongestCall);

    Server(core::LocalListener listener, std::string key, ServerInfo info,
           std::chrono::milliseconds longestCall);
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    Server(Server&&) = delete;
    Server& operator=(Server&&) = delete;
    ~Server();

    [[nodiscard]] std::uint16_t port() const noexcept { return listener_.port(); }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }

    // The next call, or null. Does not wait.
    [[nodiscard]] std::shared_ptr<Call> takeCall();

private:
    struct Connection {
        std::atomic<bool> finished{false};
        std::jthread thread;
    };

    void listen(const std::stop_token& stop);
    void serve(const core::LocalSocket& socket, const std::stop_token& stop);
    [[nodiscard]] core::HttpResponse respond(const core::HttpCall& call,
                                             const std::stop_token& stop);

    core::LocalListener listener_;
    std::string key_;
    ServerInfo info_;
    std::chrono::milliseconds longestCall_;
    std::mutex mutex_;
    std::deque<std::shared_ptr<Call>> calls_;
    std::list<Connection> connections_;  // only the thread that listens uses it
    std::jthread thread_;                // last: ends first
};

}  // namespace rtx::mcp
