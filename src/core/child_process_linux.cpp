// Linux implementation of core/child_process.hpp.

#include "core/child_process.hpp"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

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

}  // namespace

std::expected<ChildProcess, Error> ChildProcess::start(const std::filesystem::path& program,
                                                       std::span<const std::string> arguments) {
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

    posix_spawn_file_actions_t actions{};
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    const int error =
        ::posix_spawn(&pid, program.c_str(), &actions, nullptr, argv.data(), ::environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error != 0) {
        return makeError(ErrorCode::Process,
                         std::format("Cannot start {}: {}", program.string(),
                                     std::error_code{error, std::generic_category()}.message()));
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
