#include "claude/claude_code.hpp"

#include "claude/protocol.hpp"
#include "core/child_process.hpp"
#include "core/log.hpp"
#include "core/output_file.hpp"

#include <array>
#include <condition_variable>
#include <deque>
#include <format>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::claude {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::chrono::seconds kLoginTime{30};
constexpr std::size_t kLongestLine = std::size_t{16} * 1024 * 1024;  // pictures come back in them

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

[[nodiscard]] Agent::Failed failure(std::string message) {
    return {.problem = Agent::Problem::Other, .message = std::move(message)};
}

class ClaudeCode final : public Agent {
public:
    explicit ClaudeCode(ClaudeCodeConfig config)
        : config_(std::move(config)), worker_([this](const std::stop_token& stop) { work(stop); }) {
    }
    ClaudeCode(const ClaudeCode&) = delete;
    ClaudeCode& operator=(const ClaudeCode&) = delete;
    ClaudeCode(ClaudeCode&&) = delete;
    ClaudeCode& operator=(ClaudeCode&&) = delete;
    ~ClaudeCode() override {
        cancel();
        worker_.request_stop();
        worker_.join();
    }

    void ask(Question question) override {
        const std::scoped_lock lock(mutex_);
        cancelPresent();
        question_ = std::move(question);
        wake_.notify_one();
    }
    void cancel() override {
        const std::scoped_lock lock(mutex_);
        cancelPresent();
    }
    void forgetLogin() override {
        const std::scoped_lock lock(mutex_);
        signedIn_ = false;
    }
    [[nodiscard]] std::optional<Event> takeEvent() override {
        const std::scoped_lock lock(mutex_);
        if (events_.empty()) {
            return std::nullopt;
        }
        Event event = std::move(events_.front());
        events_.pop_front();
        return event;
    }

private:
    // With the lock held.
    void cancelPresent() {
        question_.reset();
        present_.request_stop();
        present_ = std::stop_source{};
        events_.clear();
    }
    // Events about a question that was cancelled meanwhile are dropped.
    void report(const std::stop_token& present, Event event) {
        const std::scoped_lock lock(mutex_);
        if (!present.stop_requested()) {
            events_.push_back(std::move(event));
        }
    }

    void work(const std::stop_token& stop) {
        while (true) {
            Question question;
            std::stop_token present;
            bool signedIn = false;
            {
                std::unique_lock lock(mutex_);
                if (!wake_.wait(lock, stop, [&] { return question_.has_value(); })) {
                    return;
                }
                question = std::move(*question_);
                question_.reset();
                present = present_.get_token();
                signedIn = signedIn_;
            }
            handle(question, signedIn, present);
        }
    }

    void handle(const Question& question, bool signedIn, const std::stop_token& present) {
        const auto program =
            config_.program.empty() ? core::findProgram("claude") : std::optional{config_.program};
        if (!program) {
            report(present,
                   Failed{.problem = Problem::NotInstalled,
                          .message =
                              "Claude Code was not found on this computer. Install it from "
                              "claude.com/claude-code, sign in, and send the message again. Or "
                              "choose the local model in Controls, Voice and Claude."});
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(config_.workingDirectory, ec);
        if (ec) {
            report(present, failure(std::format("Cannot create {}: {}",
                                                config_.workingDirectory.string(), ec.message())));
            return;
        }
        if (!signedIn) {
            auto login = checkLogin(*program, present);
            if (auto* failed = std::get_if<Failed>(&login); failed != nullptr) {
                report(present, std::move(*failed));
                return;
            }
            {
                const std::scoped_lock lock(mutex_);
                signedIn_ = true;
            }
            report(present, LoginChecked{.plan = std::get<std::string>(std::move(login))});
        }
        Event end = converse(*program, question, present);
        if (const auto* failed = std::get_if<Failed>(&end);
            failed != nullptr && failed->problem == Problem::NotSignedIn) {
            forgetLogin();
        }
        report(present, std::move(end));
    }

    [[nodiscard]] core::StartOptions options(const core::OutputFile& errors, std::string input,
                                             std::string_view key) const {
        return {.output = errors.path(),
                .readOutput = true,
                .input = std::move(input),
                .workingDirectory = config_.workingDirectory,
                .environment = childEnvironment(core::environment(), key)};
    }

    [[nodiscard]] std::variant<std::string, Failed>
    checkLogin(const std::filesystem::path& program, const std::stop_token& present) const {
        const core::OutputFile errors("claude");
        const std::vector<std::string> command{"auth", "status"};
        auto process = core::ChildProcess::start(program, command, options(errors, {}, {}));
        if (!process) {
            return failure(process.error().message);
        }
        std::string output;
        std::array<char, 4096> buffer{};
        const core::Patience patience{.deadline = Clock::now() + kLoginTime, .stop = present};
        while (true) {
            const auto size = process->read(buffer, patience);
            if (!size) {
                return failure("Claude Code does not answer");
            }
            if (*size == 0) {
                return parseLogin(output);
            }
            output.append(buffer.data(), *size);
        }
    }

    // Runs the process until its answer; it is gone when this returns.
    [[nodiscard]] Event converse(const std::filesystem::path& program, const Question& question,
                                 const std::stop_token& present) {
        const auto start = Clock::now();
        const core::OutputFile errors("claude");
        auto process = core::ChildProcess::start(program, arguments(question),
                                                 options(errors, question.text, question.key));
        if (!process) {
            return failure(process.error().message);
        }
        Ending ending;
        std::string text;  // that Claude is writing
        std::string pending;
        std::array<char, 16384> buffer{};
        while (true) {
            const auto size = process->read(
                buffer, {.deadline = Clock::now() + config_.longestSilence, .stop = present});
            if (!size) {
                return failure("Claude Code has not said anything for a long time");
            }
            if (*size == 0) {
                ending.errorOutput = errors.text();
                return explain(ending);
            }
            pending.append(buffer.data(), *size);
            if (pending.size() > kLongestLine) {
                return failure("The output of Claude Code cannot be understood");
            }
            std::size_t begin = 0;
            for (std::size_t end = pending.find('\n'); end != std::string::npos;
                 end = pending.find('\n', begin)) {
                auto line = parseLine(std::string_view{pending}.substr(begin, end - begin));
                begin = end + 1;
                if (auto finished = take(std::move(line), ending, text, present); finished) {
                    if (auto* answer = std::get_if<Answered>(&*finished); answer != nullptr) {
                        answer->seconds =
                            std::chrono::duration<double>(Clock::now() - start).count();
                        // Lets it save the conversation. It ends by itself at once.
                        const auto patience = Clock::now() + std::chrono::seconds{5};
                        while (process->read(buffer, {.deadline = patience, .stop = present})
                                   .value_or(0) > 0) {
                        }
                    }
                    return std::move(*finished);
                }
            }
            pending.erase(0, begin);
        }
    }

    // One line of the output; returns how the question ended, if it did.
    [[nodiscard]] std::optional<Event> take(Line line, Ending& ending, std::string& text,
                                            const std::stop_token& present) {
        using Result = std::optional<Event>;
        return std::visit(Overloaded{
                              [](const Ignored&) -> Result { return std::nullopt; },
                              [&](const Begun& begun) -> Result {
                                  if (!begun.problem.empty()) {
                                      core::logError("Claude Code was ended: {}", begun.problem);
                                      return failure(begun.problem + ". It was ended.");
                                  }
                                  report(present, Started{.model = begun.model});
                                  return std::nullopt;
                              },
                              [&](TextPart& part) -> Result {
                                  text = part.first ? std::move(part.text) : text + part.text;
                                  report(present, Text{.text = text});
                                  return std::nullopt;
                              },
                              [&](const RetryNotice&) -> Result {
                                  ending.retried = true;
                                  report(present, Retrying{});
                                  return std::nullopt;
                              },
                              [&](const LimitNotice& limit) -> Result {
                                  if (limit.paidUsage) {
                                      core::logError("Claude Code was ended: it used paid usage");
                                      return failure(
                                          "Your plan is used up and Claude Code went on with paid "
                                          "usage, so it was ended. To avoid this, switch off the "
                                          "extra usage in the settings of your Claude account.");
                                  }
                                  ending.resetsAt = limit.resetsAt;
                                  return std::nullopt;
                              },
                              [&](Refused& refused) -> Result {
                                  ending.refused = std::move(refused);
                                  return std::nullopt;
                              },
                              [&](Finished& finished) -> Result {
                                  if (!finished.error) {
                                      return Answered{.text = std::move(finished.text)};
                                  }
                                  ending.result = std::move(finished.text);
                                  return std::nullopt;  // explained when the process has ended
                              },
                          },
                          line);
    }

    ClaudeCodeConfig config_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<Question> question_;
    std::stop_source present_;  // of the question that is worked on
    bool signedIn_{false};
    std::deque<Event> events_;
    std::jthread worker_;  // last: it uses the rest
};

}  // namespace

std::unique_ptr<Agent> createClaudeCode(ClaudeCodeConfig config) {
    return std::make_unique<ClaudeCode>(std::move(config));
}

}  // namespace rtx::claude
