// Linux implementation of core/child_process.hpp.

#include "core/child_process.hpp"

#include <fcntl.h>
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

// The new process between fork() and exec(): only functions that are safe after a fork in a
// program with threads. Reports why it failed through `report`.
[[noreturn]] void runProgram(const char* program, char* const* argv, const char* output,
                             pid_t viewer, int report) noexcept {
    // The system ends this process together with the thread that started it.
    bool ready = ::prctl(PR_SET_PDEATHSIG, SIGKILL) == 0;
    if (::getppid() != viewer) {
        ::_exit(1);  // the viewer ended before the line above
    }
    // NOLINTBEGIN(cppcoreguidelines-pro-type-vararg)
    const int in = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    const int out = ::open(output, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    // NOLINTEND(cppcoreguidelines-pro-type-vararg)
    ready = ready && in >= 0 && out >= 0 && ::dup2(in, STDIN_FILENO) >= 0 &&
            ::dup2(out, STDOUT_FILENO) >= 0 && ::dup2(out, STDERR_FILENO) >= 0;
    if (ready) {
        ::execve(program, argv, ::environ);
    }
    const int error = errno;
    (void)!::write(report, &error, sizeof(error));
    ::_exit(127);
}

}  // namespace

std::expected<ChildProcess, Error> ChildProcess::start(const std::filesystem::path& program,
                                                       std::span<const std::string> arguments,
                                                       const std::filesystem::path& output) {
    std::vector<std::string> storage;
    storage.reserve(arguments.size() + 1);
    storage.push_back(program.string());
    storage.insert(storage.end(), arguments.begin(), arguments.end());
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (std::string& argument : storage) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);

    const auto failed = [&](int error) {
        return makeError(ErrorCode::Process,
                         std::format("Cannot start {}: {}", program.string(),
                                     std::error_code{error, std::generic_category()}.message()));
    };
    // The pipe is closed by a successful exec() and brings an error number otherwise.
    std::array<int, 2> report{};
    if (::pipe2(report.data(), O_CLOEXEC) != 0) {
        return failed(errno);
    }
    const std::string outputFile = output.empty() ? "/dev/null" : output.string();
    const pid_t viewer = ::getpid();
    const pid_t pid = ::fork();
    if (pid == 0) {
        runProgram(program.c_str(), argv.data(), outputFile.c_str(), viewer, report[1]);
    }
    const int forkError = errno;
    ::close(report[1]);
    int error = 0;
    ssize_t size = 0;
    if (pid > 0) {
        do {
            size = ::read(report[0], &error, sizeof(error));
        } while (size < 0 && errno == EINTR);
    }
    ::close(report[0]);
    if (pid < 0) {
        return failed(forkError);
    }
    if (size > 0) {
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        return failed(error);
    }
    return ChildProcess{pid};
}

ChildProcess::ChildProcess(ChildProcess&& other) noexcept
    : id_(std::exchange(other.id_, kNone)), exitCode_(other.exitCode_) {}

ChildProcess& ChildProcess::operator=(ChildProcess&& other) noexcept {
    if (this != &other) {
        terminate();
        id_ = std::exchange(other.id_, kNone);
        exitCode_ = other.exitCode_;
    }
    return *this;
}

ChildProcess::~ChildProcess() {
    terminate();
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

}  // namespace rtx::core
