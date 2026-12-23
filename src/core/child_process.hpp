#pragma once

#include "core/error.hpp"
#include "core/patience.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::core {

struct StartOptions {
    // The program prints into this file; empty: what it prints is discarded.
    std::filesystem::path output{};
    // What the program prints goes to ChildProcess::read() instead; only its error stream still
    // goes to `output`.
    bool readOutput{false};
    // What the program reads from its standard input, at most kLongestInput bytes.
    std::string input;
    std::filesystem::path workingDirectory{};  // empty: that of the viewer
    // "NAME=value", see environment(); nothing: that of the viewer.
    std::optional<std::vector<std::string>> environment;
};

// A program started by the viewer, without a console window. The destructor ends it if it is still
// running. It never outlives the viewer: the operating system ends it when the viewer ends in any
// other way, such as a crash. On Linux that happens already when the thread that called start()
// ends.
class ChildProcess {
public:
    // `program` is a full path; `arguments` are passed as they are, without a shell. What the
    // program prints is written to the file `output`, or discarded when that is empty.
    [[nodiscard]] static std::expected<ChildProcess, Error>
    start(const std::filesystem::path& program, std::span<const std::string> arguments,
          const std::filesystem::path& output = {}) {
        StartOptions options;
        options.output = output;
        return start(program, arguments, options);
    }
    // Fits into the buffer of a pipe, so that writing it never waits for the program.
    static constexpr std::size_t kLongestInput = 60000;
    [[nodiscard]] static std::expected<ChildProcess, Error>
    start(const std::filesystem::path& program, std::span<const std::string> arguments,
          const StartOptions& options);

    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;
    ChildProcess(ChildProcess&& other) noexcept;
    ChildProcess& operator=(ChildProcess&& other) noexcept;
    ~ChildProcess();

    // The exit code once the program has ended; does not wait. A program that was ended by a
    // signal or by terminate() reports a code other than 0.
    [[nodiscard]] std::optional<int> exitCode();

    // With StartOptions::readOutput: waits for output and returns its size; 0 at its end.
    [[nodiscard]] std::expected<std::size_t, Error> read(std::span<char> buffer,
                                                         const Patience& patience) const;

    // Ends the program and waits until it is gone.
    void terminate() noexcept;

private:
    ChildProcess(std::intptr_t id, std::intptr_t pipe) noexcept : id_(id), pipe_(pipe) {}
    void closePipe() noexcept;

    std::intptr_t id_{kNone};    // process handle on Windows, process id on Linux
    std::intptr_t pipe_{kNone};  // the end that is read
    std::optional<int> exitCode_;

    static constexpr std::intptr_t kNone = -1;
};

// Full path of a command-line tool that belongs to the system: from the system directory on
// Windows, from PATH on Linux. `name` has no extension. nullopt when it is not installed.
[[nodiscard]] std::optional<std::filesystem::path> findSystemTool(std::string_view name);

// Full path of a program that the user has installed: from PATH or from the folder .local/bin of
// the user. `name` has no extension.
[[nodiscard]] std::optional<std::filesystem::path> findProgram(std::string_view name);

// The environment of the viewer as "NAME=value".
[[nodiscard]] std::vector<std::string> environment();

}  // namespace rtx::core
