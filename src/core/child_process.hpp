#pragma once

#include "core/error.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rtx::core {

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
          const std::filesystem::path& output = {});

    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;
    ChildProcess(ChildProcess&& other) noexcept;
    ChildProcess& operator=(ChildProcess&& other) noexcept;
    ~ChildProcess();

    // The exit code once the program has ended; does not wait. A program that was ended by a
    // signal or by terminate() reports a code other than 0.
    [[nodiscard]] std::optional<int> exitCode();

    // Ends the program and waits until it is gone.
    void terminate() noexcept;

private:
    explicit ChildProcess(std::intptr_t id) noexcept : id_(id) {}

    std::intptr_t id_{kNone};  // process handle on Windows, process id on Linux
    std::optional<int> exitCode_;

    static constexpr std::intptr_t kNone = -1;
};

// Full path of a command-line tool that belongs to the system: from the system directory on
// Windows, from PATH on Linux. `name` has no extension. nullopt when it is not installed.
[[nodiscard]] std::optional<std::filesystem::path> findSystemTool(std::string_view name);

}  // namespace rtx::core
