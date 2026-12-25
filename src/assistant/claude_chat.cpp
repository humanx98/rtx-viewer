#include "assistant/claude_chat.hpp"

#include "assistant/commands.hpp"
#include "assistant/replies.hpp"
#include "core/log.hpp"
#include "core/random_key.hpp"
#include "scene/names.hpp"

#include <algorithm>
#include <format>
#include <utility>
#include <variant>

namespace rtx::assistant {

namespace {

constexpr std::size_t kLongestMessage = 4000;  // characters
constexpr std::size_t kShownLooks = 10;
constexpr std::size_t kLongestScene = 6000;  // bytes that are sent without being asked for

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

[[nodiscard]] std::string randomUuid() {
    std::string key = core::randomKey();
    key[12] = '4';  // version: random
    key[16] = '8';  // variant
    return std::format("{}-{}-{}-{}-{}", key.substr(0, 8), key.substr(8, 4), key.substr(12, 4),
                       key.substr(16, 4), key.substr(20));
}

[[nodiscard]] Reply plain(std::string line) {
    return {.blocks = {std::move(line)}, .error = false};
}

}  // namespace

ClaudeChat::ClaudeChat(operations::SceneOperations& operations, mcp::SceneTools& tools,
                       std::unique_ptr<claude::Agent> agent, Answer answer)
    : operations_(&operations), tools_(&tools), agent_(std::move(agent)),
      answer_(std::move(answer)) {}

double ClaudeChat::seconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - since_).count();
}

std::optional<std::string> ClaudeChat::refusal(std::string_view message) const {
    if (busy()) {
        return "The previous message is still being worked on; send this one afterwards";
    }
    if (scene::characterCount(message) > kLongestMessage) {
        return std::format("The message is too long: at most {} characters", kLongestMessage);
    }
    return std::nullopt;
}

void ClaudeChat::run(std::string_view message, std::string_view model) {
    message_ = message;
    model_ = model;
    ++number_;
    group_ = operations_->newGroup();
    running_ = 0;
    changes_ = 0;
    undid_ = false;
    looks_.clear();
    text_.clear();
    retrying_ = false;
    since_ = std::chrono::steady_clock::now();
    state_ = State::Waiting;
}

void ClaudeChat::stop() {
    if (!busy()) {
        return;
    }
    agent_->cancel();
    if (!begun_) {
        conversation_.clear();  // it may exist or not
    }
    knownScene_.clear();
    const bool changing = running_ > 0;
    finish(failure(changes_ == 0 && !changing
                       ? "Stopped. Nothing was changed."
                       : "Stopped. The changes before it stay; /undo takes them back."));
}

void ClaudeChat::newConversation() {
    if (!busy()) {
        conversation_.clear();
        begun_ = false;
        knownScene_.clear();
    }
}

void ClaudeChat::forgetLogin() {
    if (!busy()) {
        agent_->forgetLogin();
        plan_.clear();
    }
}

void ClaudeChat::close() {
    if (!busy()) {
        server_.reset();
    }
}

void ClaudeChat::finish(Reply reply) {
    state_ = State::Idle;
    text_.clear();
    retrying_ = false;
    if (!looks_.empty()) {
        std::string line = "Looked at: ";
        for (std::size_t i = 0; i < std::min(looks_.size(), kShownLooks); ++i) {
            line += (i == 0 ? "" : ", ") + looks_[i];
        }
        if (looks_.size() > kShownLooks) {
            line += std::format(" and {} more", looks_.size() - kShownLooks);
        }
        looks_.clear();
        Reply looked = plain(std::move(line));
        looked.turn = number_;
        looked.detail = true;
        answer_(std::move(looked));
    }
    reply.turn = number_;
    if (changes_ > 0) {
        reply.changes =
            Changes{.count = changes_, .mark = undid_ ? 0 : operations_->newestChange(group_)};
    }
    answer_(std::move(reply));
}

std::string ClaudeChat::withScene() {
    std::string scene = mcp::describeScene(operations_->scene());
    if (scene == knownScene_) {
        return message_;
    }
    std::string question =
        scene.size() <= kLongestScene
            ? std::format("<scene>{}</scene>\n\n{}", scene, message_)
            : std::format("<scene>Changed, and too long to show here. Use list_scene and "
                          "describe_object.</scene>\n\n{}",
                          message_);
    knownScene_ = std::move(scene);
    return question;
}

void ClaudeChat::ask() {
    if (server_ == nullptr) {
        auto server = mcp::Server::start(0, core::randomKey(),
                                         {.instructions = {}, .tools = mcp::sceneTools()});
        if (!server) {
            finish(failure(std::format("Claude cannot reach the viewer: {}. Nothing was changed.",
                                       server.error().message)));
            return;
        }
        server_ = std::move(*server);
    }
    if (conversation_.empty()) {
        conversation_ = randomUuid();
        begun_ = false;
        knownScene_.clear();
    }
    agent_->ask({.text = withScene(),
                 .instructions = std::string{mcp::sceneInstructions()},
                 .model = model_,
                 .conversation = conversation_,
                 .begins = !begun_,
                 .port = server_->port(),
                 .key = server_->key()});
    state_ = State::Starting;
}

void ClaudeChat::update() {
    if (state_ == State::Waiting && operations_->idle()) {
        ask();
    }
    takeCalls();
    using A = claude::Agent;
    while (auto event = agent_->takeEvent()) {
        std::visit(Overloaded{
                       [&](A::LoginChecked& login) { plan_ = std::move(login.plan); },
                       [&](A::Started& started) {
                           answeredBy_ = std::move(started.model);
                           begun_ = true;
                           if (running_ == 0) {
                               state_ = State::Thinking;
                           }
                       },
                       [&](A::Text& part) {
                           text_ = std::move(part.text);
                           retrying_ = false;
                       },
                       [&](const A::Retrying&) { retrying_ = true; },
                       [&](const A::Answered& answer) { answered(answer); },
                       [&](const A::Failed& problem) { failed(problem); },
                   },
                   *event);
    }
}

void ClaudeChat::takeCalls() {
    while (server_ != nullptr) {
        auto call = server_->takeCall();
        if (call == nullptr) {
            return;
        }
        if (state_ != State::Thinking && state_ != State::Working && state_ != State::Starting) {
            call->answer(
                {.text = "The user has stopped this. Nothing was done.", .png = {}, .error = true});
            continue;
        }
        state_ = State::Working;
        retrying_ = false;
        ++running_;
        const std::string tool = call->tool().name;
        tools_->run(std::move(call), group_, mcp::Access::Change,
                    [this, tool, message = number_](const mcp::Finished& finished) {
                        finishedCall(message, tool, finished);
                    });
    }
}

void ClaudeChat::finishedCall(std::uint64_t message, const std::string& tool,
                              const mcp::Finished& finished) {
    const bool present = busy() && message == number_;
    if (present) {
        --running_;
        if (running_ == 0 && state_ == State::Working) {
            state_ = State::Thinking;
        }
    }
    const auto look = [&](std::string what) {
        if (present && !std::ranges::contains(looks_, what)) {
            looks_.push_back(std::move(what));
        }
    };
    if (tool == mcp::kSnapshotTool) {
        look("a snapshot");
    }
    bool changing = !finished.problem.empty();
    for (const operations::Step& step : finished.steps) {
        if (operations::onlyReads(step.operation)) {
            look(formatCommand(step.operation));
            continue;
        }
        changing = true;
        undid_ = undid_ || (present && std::holds_alternative<operations::Undo>(step.operation));
        if (present && finished.problem.empty() && step.result &&
            operations::isChange(*step.result)) {
            ++changes_;
        }
    }
    if (changing) {
        Reply reply = describe(finished);
        reply.turn = message;
        reply.detail = true;
        answer_(std::move(reply));
    }
}

void ClaudeChat::answered(const claude::Agent::Answered& answer) {
    core::logInfo("Claude ({}): {:.2f} s, {} changes", answeredBy_, answer.seconds, changes_);
    // Claude has seen the results of its own changes.
    knownScene_ = mcp::describeScene(operations_->scene());
    finish(plain(answer.text.empty() ? "Done." : answer.text));
}

void ClaudeChat::failed(const claude::Agent::Failed& problem) {
    knownScene_.clear();
    if (problem.problem == claude::Agent::Problem::UnknownConversation && begun_) {
        core::logWarn("Claude: {}; a new conversation begins", problem.message);
        answer_(plain("Claude Code does not know the earlier messages any more; a new conversation "
                      "begins."));
        conversation_.clear();
        ask();
        return;
    }
    if (!begun_) {
        conversation_.clear();
    }
    core::logWarn("Claude: {}", problem.message);
    finish(
        failure(std::format("{}{} {}", problem.message, problem.message.ends_with('.') ? "" : ".",
                            changes_ == 0 ? "Nothing was changed."
                                          : "The changes before it stay; /undo takes them back.")));
}

}  // namespace rtx::assistant
