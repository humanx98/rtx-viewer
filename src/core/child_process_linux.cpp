// Linux implementation of core/child_process.hpp.

#include "core/child_process.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <format>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace rtx::core {

namespace {

[[nodiscard]] int toExitCode(int status) noexcept {
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

// A file descriptor that is closed with this object.
class Descriptor {
public:
    explicit Descriptor(int value = -1) noexcept : value_(value) {}
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    Descriptor(Descriptor&&) = delete;
    Descriptor& operator=(Descriptor&&) = delete;
    ~Descriptor() { reset(); }

    void reset(int value = -1) noexcept {
        if (value_ >= 0) {
            ::close(value_);
        }
        value_ = value;
    }
    [[nodiscard]] int get() const noexcept { return value_; }
    [[nodiscard]] int release() noexcept { return std::exchange(value_, -1); }

private:
    int value_;
};

[[nodiscard]] bool createPipe(Descriptor& read, Descriptor& write) {
    std::array<int, 2> ends{};
    if (::pipe2(ends.data(), O_CLOEXEC) != 0) {
        return false;
    }
    read.reset(ends[0]);
    write.reset(ends[1]);
    return true;
}

[[nodiscard]] std::vector<char*> pointers(std::vector<std::string>& texts) {
    std::vector<char*> result;
    result.reserve(texts.size() + 1);
    for (std::string& text : texts) {
        result.push_back(text.data());
    }
    result.push_back(nullptr);
    return result;
}

struct Launch {
    const char* program{nullptr};
    char* const* argv{nullptr};
    char* const* environment{nullptr};
    const char* directory{nullptr};  // null: unchanged
    int in{-1};
    int out{-1};
    int error{-1};
    pid_t viewer{0};
    int report{-1};
};

// The new process between fork() and exec(): only functions that are safe after a fork in a
// program with threads. Reports why it failed through `report`.
[[noreturn]] void runProgram(const Launch& launch) noexcept {
    // The system ends this process together with the thread that started it.
    bool ready = ::prctl(PR_SET_PDEATHSIG, SIGKILL) == 0;
    if (::getppid() != launch.viewer) {
        ::_exit(1);  // the viewer ended before the line above
    }
    ready = ready && ::dup2(launch.in, STDIN_FILENO) >= 0 &&
            ::dup2(launch.out, STDOUT_FILENO) >= 0 && ::dup2(launch.error, STDERR_FILENO) >= 0 &&
            (launch.directory == nullptr || ::chdir(launch.directory) == 0);
    if (ready) {
        ::execve(launch.program, launch.argv, launch.environment);
    }
    const int error = errno;
    (void)!::write(launch.report, &error, sizeof(error));
    ::_exit(127);
}

}  // namespace

std::expected<ChildProcess, Error> ChildProcess::start(const std::filesystem::path& program,
                                                       std::span<const std::string> arguments,
                                                       const StartOptions& options) {
    std::vector<std::string> words;
    words.reserve(arguments.size() + 1);
    words.push_back(program.string());
    words.insert(words.end(), arguments.begin(), arguments.end());
    const std::vector<char*> argv = pointers(words);
    std::vector<std::string> variables = options.environment.value_or(std::vector<std::string>{});
    const std::vector<char*> environment = pointers(variables);

    const auto failed = [&](int error) {
        return makeError(ErrorCode::Process,
                         std::format("Cannot start {}: {}", program.string(),
                                     std::error_code{error, std::generic_category()}.message()));
    };
    if (options.input.size() > kLongestInput) {
        return makeError(ErrorCode::Process, "The input for a program is too long");
    }
    const std::string outputFile = options.output.empty() ? "/dev/null" : options.output.string();
    // NOLINTBEGIN(cppcoreguidelines-pro-type-vararg)
    Descriptor in{::open("/dev/null", O_RDONLY | O_CLOEXEC)};
    const Descriptor file{
        ::open(outputFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)};
    // NOLINTEND(cppcoreguidelines-pro-type-vararg)
    if (in.get() < 0 || file.get() < 0) {
        return failed(errno);
    }
    if (!options.input.empty()) {
        Descriptor write;
        if (!createPipe(in, write)) {
            return failed(errno);
        }
        // The end of the pipe that is read is open here, so this neither waits nor signals.
        if (::write(write.get(), options.input.data(), options.input.size()) !=
            static_cast<ssize_t>(options.input.size())) {
            return failed(errno);
        }
    }
    Descriptor read;
    Descriptor out;
    if (options.readOutput && !createPipe(read, out)) {
        return failed(errno);
    }
    // The pipe is closed by a successful exec() and brings an error number otherwise.
    Descriptor reportRead;
    Descriptor reportWrite;
    if (!createPipe(reportRead, reportWrite)) {
        return failed(errno);
    }
    const Launch launch{
        .program = words.front().c_str(),
        .argv = argv.data(),
        .environment = options.environment ? environment.data() : ::environ,
        .directory = options.workingDirectory.empty() ? nullptr : options.workingDirectory.c_str(),
        .in = in.get(),
        .out = options.readOutput ? out.get() : file.get(),
        .error = file.get(),
        .viewer = ::getpid(),
        .report = reportWrite.get()};
    const pid_t pid = ::fork();
    if (pid == 0) {
        runProgram(launch);
    }
    const int forkError = errno;
    reportWrite.reset();
    int error = 0;
    ssize_t size = 0;
    if (pid > 0) {
        do {
            size = ::read(reportRead.get(), &error, sizeof(error));
        } while (size < 0 && errno == EINTR);
    }
    if (pid < 0) {
        return failed(forkError);
    }
    if (size > 0) {
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        return failed(error);
    }
    return ChildProcess{pid, options.readOutput ? read.release() : kNone};
}

ChildProcess::ChildProcess(ChildProcess&& other) noexcept
    : id_(std::exchange(other.id_, kNone)), pipe_(std::exchange(other.pipe_, kNone)),
      exitCode_(other.exitCode_) {}

ChildProcess& ChildProcess::operator=(ChildProcess&& other) noexcept {
    if (this != &other) {
        terminate();
        closePipe();
        id_ = std::exchange(other.id_, kNone);
        pipe_ = std::exchange(other.pipe_, kNone);
        exitCode_ = other.exitCode_;
    }
    return *this;
}

ChildProcess::~ChildProcess() {
    terminate();
    closePipe();
}

void ChildProcess::closePipe() noexcept {
    if (pipe_ != kNone) {
        ::close(static_cast<int>(pipe_));
        pipe_ = kNone;
    }
}

std::expected<std::size_t, Error> ChildProcess::read(std::span<char> buffer,
                                                     const Patience& patience) const {
    constexpr int kPollMilliseconds = 50;
    while (pipe_ != kNone) {
        pollfd entry{.fd = static_cast<int>(pipe_), .events = POLLIN, .revents = 0};
        const int ready = ::poll(&entry, 1, kPollMilliseconds);
        if (ready > 0) {
            const ssize_t size = ::read(static_cast<int>(pipe_), buffer.data(), buffer.size());
            if (size >= 0) {
                return static_cast<std::size_t>(size);
            }
        }
        if (ready != 0 && errno != EINTR && errno != EAGAIN) {
            break;
        }
        if (patience.over()) {
            return makeError(ErrorCode::Process, patience.stop.stop_requested()
                                                     ? "Stopped"
                                                     : "The program gave no output in time");
        }
    }
    return 0;
}

std::optional<int> ChildProcess::exitCode() {
    if (id_ != kNone) {
        int status = 0;
        const pid_t result = ::waitpid(static_cast<pid_t>(id_), &status, WNOHANG);
        if (result != 0) {  // 0: still running
            exitCode_ = result < 0 ? 1 : toExitCode(status);
            id_ = kNone;
        }
    }
    return exitCode_;
}

void ChildProcess::terminate() noexcept {
    if (id_ == kNone) {
        return;
    }
    ::kill(static_cast<pid_t>(id_), SIGKILL);
    int status = 0;
    while (::waitpid(static_cast<pid_t>(id_), &status, 0) < 0 && errno == EINTR) {
    }
    id_ = kNone;
    exitCode_ = 1;
}

std::optional<std::filesystem::path> findSystemTool(std::string_view name) {
    const char* env = std::getenv("PATH");
    std::string_view rest = env != nullptr ? env : "/usr/local/bin:/usr/bin:/bin";
    while (!rest.empty()) {
        const std::size_t colon = rest.find(':');
        const std::string_view directory = rest.substr(0, colon);
        rest = colon == std::string_view::npos ? std::string_view{} : rest.substr(colon + 1);
        if (!directory.starts_with('/')) {
            continue;  // an empty or relative entry means the current directory
        }
        std::filesystem::path tool = std::filesystem::path{directory} / name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(tool, ec) && ::access(tool.c_str(), X_OK) == 0) {
            return tool;
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> findProgram(std::string_view name) {
    if (auto tool = findSystemTool(name); tool) {
        return tool;
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home == '/') {
        std::filesystem::path program = std::filesystem::path{home} / ".local" / "bin" / name;
        if (::access(program.c_str(), X_OK) == 0) {
            return program;
        }
    }
    return std::nullopt;
}

std::vector<std::string> environment() {
    std::vector<std::string> variables;
    for (char* const* variable = ::environ; *variable != nullptr; ++variable) {
        variables.emplace_back(*variable);
    }
    return variables;
}

}  // namespace rtx::core
