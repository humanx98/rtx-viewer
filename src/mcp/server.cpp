#include "mcp/server.hpp"

#include "core/local_http.hpp"
#include "core/log.hpp"

#include <utility>
#include <variant>

namespace rtx::mcp {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t kMostConnections = 32;
// For receiving a request and for sending its answer.
constexpr std::chrono::seconds kTransfer{10};

}  // namespace

bool Call::begin() {
    const std::scoped_lock lock(mutex_);
    begun_ = !abandoned_;
    return begun_;
}

void Call::answer(ToolResult result) {
    const std::scoped_lock lock(mutex_);
    result_ = std::move(result);
    changed_.notify_all();
}

ToolResult Call::wait(const std::stop_token& stop, std::chrono::milliseconds longest) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, stop, longest, [&] { return result_.has_value(); });
    if (result_) {
        return std::move(*result_);
    }
    abandoned_ = true;
    return {.text = begun_ ? "The viewer has begun this but not finished it in time. Look at the "
                             "scene before you repeat it."
                           : "The viewer is busy. Nothing was done.",
            .png = {},
            .error = true};
}

std::expected<std::unique_ptr<Server>, core::Error>
Server::start(std::uint16_t port, std::string key, ServerInfo info,
              std::chrono::milliseconds longestCall) {
    return core::LocalListener::open(port).transform([&](core::LocalListener listener) {
        return std::make_unique<Server>(std::move(listener), std::move(key), info, longestCall);
    });
}

Server::Server(core::LocalListener listener, std::string key, ServerInfo info,
               std::chrono::milliseconds longestCall)
    : listener_(std::move(listener)), key_(std::move(key)), info_(info), longestCall_(longestCall),
      thread_([this](const std::stop_token& stop) { listen(stop); }) {}

Server::~Server() {
    thread_.request_stop();
    thread_.join();
}

std::shared_ptr<Call> Server::takeCall() {
    const std::scoped_lock lock(mutex_);
    if (calls_.empty()) {
        return nullptr;
    }
    auto call = std::move(calls_.front());
    calls_.pop_front();
    return call;
}

void Server::listen(const std::stop_token& stop) {
    while (!stop.stop_requested()) {
        auto socket =
            listener_.accept({.deadline = Clock::now() + std::chrono::seconds{1}, .stop = stop});
        connections_.remove_if([](const Connection& c) { return c.finished.load(); });
        if (!socket || connections_.size() >= kMostConnections) {
            continue;  // nobody came, or too many are here: the connection is closed
        }
        Connection& connection = connections_.emplace_back();
        connection.thread = std::jthread(
            [this, &connection, socket = std::move(*socket)](const std::stop_token& ending) {
                serve(socket, ending);
                connection.finished = true;
            });
    }
    connections_.clear();  // asks them to stop and waits
}

void Server::serve(const core::LocalSocket& socket, const std::stop_token& stop) {
    const auto call =
        core::receiveHttp(socket, {.deadline = Clock::now() + kTransfer, .stop = stop});
    const core::HttpResponse response = call ? respond(*call, stop) : call.error();
    if (response.status != 0) {
        const auto sent = socket.send(core::formatHttpResponse(response),
                                      {.deadline = Clock::now() + kTransfer, .stop = {}});
        if (!sent) {
            core::logWarn("MCP: an answer was not taken: {}", sent.error().message);
        }
    }
}

core::HttpResponse Server::respond(const core::HttpCall& call, const std::stop_token& stop) {
    if (auto refusal = refuse(call, port(), key_); refusal) {
        if (refusal->status != 405) {  // Claude Code asks for a stream each time
            core::logWarn("MCP: refused a request with status {}", refusal->status);
        }
        return std::move(*refusal);
    }
    auto handled = handleMessage(info_, call.body);
    if (auto* response = std::get_if<core::HttpResponse>(&handled); response != nullptr) {
        return std::move(*response);
    }
    auto& request = std::get<CallRequest>(handled);
    const auto waiting = std::make_shared<Call>(std::move(request.call));
    {
        const std::scoped_lock lock(mutex_);
        calls_.push_back(waiting);
    }
    return formatResult(request.id, waiting->wait(stop, longestCall_));
}

}  // namespace rtx::mcp
