#include "language/llama_server/llama_server.hpp"

#include "core/child_process.hpp"
#include "core/local_http.hpp"
#include "core/log.hpp"
#include "language/llama_server/protocol.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace rtx::language {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::chrono::milliseconds kPoll{50};
constexpr std::chrono::seconds kEndingTime{1};
constexpr int kPortAttempts = 3;

[[nodiscard]] double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

[[nodiscard]] std::unexpected<core::Error> failure(std::string message) {
    return core::makeError(core::ErrorCode::Language, std::move(message));
}

// 128 random bits, so that no other program or web page can use the server.
[[nodiscard]] std::string randomKey() {
    std::random_device random;
    return std::format("{:08x}{:08x}{:08x}{:08x}", random(), random(), random(), random());
}

// A file for what a program prints; it is removed with this object.
class OutputFile {
public:
    explicit OutputFile(std::string_view kind)
        : path_(std::filesystem::temp_directory_path() /
                std::format("rtx-viewer-{}-{}.log", kind, randomKey())) {}
    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;
    OutputFile(OutputFile&&) = delete;
    OutputFile& operator=(OutputFile&&) = delete;
    ~OutputFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    [[nodiscard]] std::string text() const {
        std::ifstream in(path_, std::ios::binary);
        return {std::istreambuf_iterator<char>{in}, {}};
    }

private:
    std::filesystem::path path_;
};

// A started server. The members end in reverse order: the program before its output file.
struct Running {
    Engine engine;
    std::string deviceName;
    std::uint16_t port{0};
    std::string key;
    std::unique_ptr<OutputFile> output;
    core::ChildProcess process;
};

class LlamaServer final : public LanguageModel {
public:
    explicit LlamaServer(LlamaServerTimes times)
        : times_(times), worker_([this](const std::stop_token& stop) { work(stop); }) {}
    LlamaServer(const LlamaServer&) = delete;
    LlamaServer& operator=(const LlamaServer&) = delete;
    LlamaServer(LlamaServer&&) = delete;
    LlamaServer& operator=(LlamaServer&&) = delete;
    ~LlamaServer() override {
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

    void release() override {
        const std::scoped_lock lock(mutex_);
        releaseWanted_ = true;
        wake_.notify_one();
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
        std::erase_if(events_, [](const Event& e) {
            return std::holds_alternative<Answered>(e) || std::holds_alternative<Failed>(e);
        });
    }

    // Events about a question that was cancelled meanwhile are dropped.
    void report(const std::stop_token& present, Event event) {
        const std::scoped_lock lock(mutex_);
        if (!present.stop_requested()) {
            events_.push_back(std::move(event));
        }
    }
    void report(Event event) { report(std::stop_token{}, std::move(event)); }

    void work(const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            std::optional<Question> question;
            std::stop_token present;
            bool releaseNow = false;
            {
                std::unique_lock lock(mutex_);
                const auto something = [&] { return question_.has_value() || releaseWanted_; };
                if (running_) {
                    // Wakes up now and then to notice a server that has crashed.
                    wake_.wait_for(lock, stop, std::chrono::seconds{1}, something);
                } else {
                    wake_.wait(lock, stop, something);
                }
                question = std::exchange(question_, std::nullopt);
                present = present_.get_token();
                // A new question needs the server again.
                releaseNow = std::exchange(releaseWanted_, false) && !question;
            }
            if (stop.stop_requested()) {
                break;
            }
            if (question) {
                handle(*question, present);
                lastUse_ = Clock::now();
            } else if (running_ && (releaseNow || Clock::now() - lastUse_ >= times_.unused ||
                                    running_->process.exitCode())) {
                end();
            }
        }
        running_.reset();
    }

    void end() {
        if (running_) {
            running_.reset();
            report(Released{});
        }
    }

    void handle(const Question& question, const std::stop_token& present) {
        if (running_ && (running_->engine != question.engine || running_->process.exitCode())) {
            end();
        }
        if (!running_) {
            report(LoadStarted{});
            const auto start = Clock::now();
            Loaded loaded;
            if (auto started = load(question.engine, loaded.fallbackReason, present); !started) {
                report(present, Failed{std::move(started.error())});
                report(Released{});
                return;
            }
            loaded.device = running_->deviceName;
            loaded.seconds = secondsSince(start);
            report(std::move(loaded));
        }
        const auto start = Clock::now();
        auto answer = post(question, present);
        if (present.stop_requested()) {
            // The server works on until it notices the closed connection, which is soon.
            return;
        }
        if (!answer) {
            report(present, Failed{std::move(answer.error())});
            return;
        }
        answer->seconds = secondsSince(start);
        report(present, std::move(*answer));
    }

    [[nodiscard]] std::expected<Answered, core::Error> post(const Question& question,
                                                            const std::stop_token& present) {
        const auto reply =
            core::sendHttp({.port = running_->port,
                            .path = "/v1/chat/completions",
                            .key = running_->key,
                            .body = llama_server::formatQuestion(question)},
                           {.deadline = Clock::now() + times_.answer, .stop = present});
        if (reply) {
            return llama_server::parseAnswer(reply->status, reply->body);
        }
        if (present.stop_requested()) {
            return std::unexpected(reply.error());
        }
        // A server that hangs, has crashed or breaks its connections is not used again.
        // A process that crashes closes its connections a little before it is gone.
        const auto start = Clock::now();
        while (!running_->process.exitCode() && Clock::now() - start < kEndingTime) {
            std::this_thread::sleep_for(kPoll);
        }
        const bool crashed = running_->process.exitCode().has_value();
        end();
        return failure(
            crashed ? std::string{"The language model ended unexpectedly while it was "
                                  "working"}
                    : std::format("The language model gave no answer ({})", reply.error().message));
    }

    // Starts the server on the wanted device, or on the CPU when the GPU cannot do it.
    [[nodiscard]] std::expected<void, core::Error>
    load(const Engine& engine, std::string& fallbackReason, const std::stop_token& present) {
        using Kind = llama_server::StartProblem::Kind;
        if (engine.device.kind == core::ComputeDevice::Kind::Gpu) {
            const auto device = serverDevice(engine, present);
            if (present.stop_requested()) {
                return failure("Stopped");
            }
            if (!device) {
                fallbackReason = std::format("llama-server cannot use {}", engine.device.name);
            } else {
                auto problem = start(engine, *device, engine.device.name, present);
                if (!problem) {
                    return {};
                }
                if (problem->kind == Kind::BadModel || present.stop_requested()) {
                    return failure("The language model cannot be loaded: " + problem->message);
                }
                fallbackReason = std::format("{}: {}", engine.device.name, problem->message);
            }
            core::logWarn("Language model: {}; trying the CPU", fallbackReason);
        }
        if (auto problem = start(engine, "", core::ComputeDevice{}.name, present); problem) {
            return failure("The language model cannot be loaded: " + problem->message);
        }
        return {};
    }

    // The server numbers the GPUs in its own way.
    [[nodiscard]] static std::optional<std::string> serverDevice(const Engine& engine,
                                                                 const std::stop_token& present) {
        const OutputFile output("devices");
        const std::vector<std::string> arguments{"--list-devices"};
        auto process = core::ChildProcess::start(engine.server, arguments, output.path());
        if (!process) {
            return std::nullopt;
        }
        const core::Patience patience{.deadline = Clock::now() + std::chrono::seconds{30},
                                      .stop = present};
        while (!process->exitCode()) {
            if (patience.over()) {
                return std::nullopt;
            }
            std::this_thread::sleep_for(kPoll);
        }
        return llama_server::findDevice(output.text(), engine.device);
    }

    // Nothing on success; `running_` is then set.
    [[nodiscard]] std::optional<llama_server::StartProblem> start(const Engine& engine,
                                                                  const std::string& device,
                                                                  const std::string& deviceName,
                                                                  const std::stop_token& present) {
        using llama_server::StartProblem;
        StartProblem problem;
        for (int attempt = 0; attempt < kPortAttempts; ++attempt) {
            const auto port = core::LocalSocket::freePort();
            if (!port) {
                return StartProblem{.message = port.error().message};
            }
            const std::string key = randomKey();
            auto output = std::make_unique<OutputFile>("llama-server");
            auto process = core::ChildProcess::start(
                engine.server, llama_server::serverArguments(engine.modelFile, device, *port, key),
                output->path());
            if (!process) {
                return StartProblem{.message = process.error().message};
            }
            Running candidate{.engine = engine,
                              .deviceName = deviceName,
                              .port = *port,
                              .key = key,
                              .output = std::move(output),
                              .process = std::move(*process)};
            const auto failed = waitUntilReady(candidate, present);
            if (!failed) {
                running_ = std::make_unique<Running>(std::move(candidate));
                return std::nullopt;
            }
            problem = *failed;
            if (problem.kind != StartProblem::Kind::PortTaken) {
                break;
            }
        }
        return problem;
    }

    [[nodiscard]] std::optional<llama_server::StartProblem>
    waitUntilReady(Running& candidate, const std::stop_token& present) const {
        const core::Patience patience{.deadline = Clock::now() + times_.loading, .stop = present};
        while (true) {
            if (candidate.process.exitCode()) {
                const std::string output = candidate.output->text();
                constexpr std::size_t kLogged = 2000;
                core::logWarn("llama-server ended while loading; its last output:\n{}",
                              output.substr(output.size() - std::min(output.size(), kLogged)));
                return llama_server::explainStart(output);
            }
            if (patience.over()) {
                return llama_server::StartProblem{
                    .message = present.stop_requested() ? "stopped" : "loading took too long"};
            }
            // Needs the key, so that another program on this port is not taken for the server.
            const auto reply = core::sendHttp(
                {.port = candidate.port, .path = "/v1/models", .key = candidate.key, .body = {}},
                {.deadline = Clock::now() + std::chrono::seconds{2}, .stop = present});
            if (reply && reply->status == 200) {
                const auto health = core::sendHttp(
                    {.port = candidate.port, .path = "/health", .key = {}, .body = {}},
                    {.deadline = Clock::now() + std::chrono::seconds{2}, .stop = present});
                if (health && health->status == 200) {
                    return std::nullopt;
                }
            }
            std::this_thread::sleep_for(kPoll);
        }
    }

    LlamaServerTimes times_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<Question> question_;
    std::stop_source present_;  // of the question that was asked last
    bool releaseWanted_{false};
    std::deque<Event> events_;

    // Only the worker uses these.
    std::unique_ptr<Running> running_;
    Clock::time_point lastUse_;

    std::jthread worker_;  // last: ends first
};

}  // namespace

std::unique_ptr<LanguageModel> createLlamaServer(LlamaServerTimes times) {
    return std::make_unique<LlamaServer>(times);
}

}  // namespace rtx::language
