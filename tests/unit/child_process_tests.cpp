#include "core/child_process.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using rtx::core::ChildProcess;

namespace {

// CMake is on every machine that builds the project and offers small portable commands.
std::expected<ChildProcess, rtx::core::Error> runCmake(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), "-E");
    return ChildProcess::start(RTX_TEST_CMAKE, arguments);
}

std::optional<int> waitFor(ChildProcess& process) {
    for (int i = 0; i < 1000; ++i) {
        if (const auto code = process.exitCode(); code) {
            return code;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("a child process reports its exit code", "[process]") {
    auto good = runCmake({"true"});
    auto bad = runCmake({"false"});
    REQUIRE(good);
    REQUIRE(bad);
    CHECK(waitFor(*good) == 0);
    CHECK(good->exitCode() == 0);  // can be asked again
    const auto code = waitFor(*bad);
    REQUIRE(code);
    CHECK(*code != 0);
}

TEST_CASE("arguments reach the child process unchanged", "[process]") {
    const std::string name = "rtx-viewer тест & 'x' %PATH% $HOME.tmp";
    const auto file = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove(file);
    auto touch = runCmake({"touch", file.string()});
    REQUIRE(touch);
    CHECK(waitFor(*touch) == 0);
    CHECK(std::filesystem::exists(file));
    std::filesystem::remove(file);

    // Quotes and backslashes: cmake compares the strings in its own command line.
    const std::string value = R"(quote " and \" end\)";
    const auto script = std::filesystem::temp_directory_path() / "rtx-viewer-arguments.cmake";
    std::ofstream(script) << "if(NOT VALUE STREQUAL [==[" << value << "]==])\n"
                          << "message(FATAL_ERROR \"changed\")\nendif()\n";
    const std::vector<std::string> arguments{"-DVALUE=" + value, "-P", script.string()};
    auto compare = ChildProcess::start(RTX_TEST_CMAKE, arguments);
    REQUIRE(compare);
    CHECK(waitFor(*compare) == 0);
    std::filesystem::remove(script);
}

TEST_CASE("the output of a child process can be read", "[process]") {
    const auto file = std::filesystem::temp_directory_path() / "rtx-viewer-output тест.txt";
    {
        const std::vector<std::string> arguments{"-E", "echo", "Привіт"};
        auto process = ChildProcess::start(RTX_TEST_CMAKE, arguments, file);
        REQUIRE(process);
        CHECK(waitFor(*process) == 0);
    }
    std::string text;
    {
        std::ifstream in(file);
        std::getline(in, text);
    }
    CHECK(text.starts_with("Привіт"));
    CHECK(std::filesystem::remove(file));
}

TEST_CASE("a running child process can be ended", "[process]") {
    auto process = runCmake({"sleep", "60"});
    REQUIRE(process);
    CHECK_FALSE(process->exitCode());
    ChildProcess moved = std::move(*process);
    const auto start = std::chrono::steady_clock::now();
    moved.terminate();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{10});
    REQUIRE(moved.exitCode());
    CHECK(*moved.exitCode() != 0);
}

TEST_CASE("a missing program is an error", "[process]") {
    const auto missing = std::filesystem::temp_directory_path() / "rtx-no-such-program.exe";
    const auto process = ChildProcess::start(missing, {});
    REQUIRE_FALSE(process);
    CHECK(process.error().code == rtx::core::ErrorCode::Process);
    CHECK_FALSE(rtx::core::findSystemTool("rtx-no-such-program"));
}

namespace {

std::string readAll(const ChildProcess& process) {
    std::string text;
    std::array<char, 7> buffer{};  // smaller than the output
    while (true) {
        const auto size = process.read(
            buffer,
            {.deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20}, .stop = {}});
        REQUIRE(size);
        if (*size == 0) {
            return text;
        }
        text.append(buffer.data(), *size);
    }
}

}  // namespace

TEST_CASE("input, folder and environment of a child process are chosen", "[process]") {
    // Only presence is checked: an environment can hold secrets and must not get into a log.
    CHECK_FALSE(rtx::core::environment().empty());

    const auto folder = std::filesystem::temp_directory_path() / "rtx-viewer папка";
    std::filesystem::create_directories(folder);
    const auto script = folder / "check.cmake";
    // The script compares by itself: programs write to a pipe in the code page of the system.
    std::ofstream(script) << "if(NOT \"$ENV{RTX_TEST_VALUE}\" STREQUAL \"так\")\n"
                             "message(FATAL_ERROR \"value\")\nendif()\n"
                             "if(DEFINED ENV{PATH})\n"
                             "message(FATAL_ERROR \"inherited\")\nendif()\n"
                             "if(NOT CMAKE_CURRENT_BINARY_DIR MATCHES \"rtx-viewer папка$\")\n"
                             "message(FATAL_ERROR \"folder\")\nendif()\n"
                             "message(STATUS \"all as wanted\")\n";
    std::vector<std::string> variables{"RTX_TEST_VALUE=так"};
#ifdef _WIN32
    variables.emplace_back("SystemRoot=C:\\Windows");  // programs do not start without it
#endif
    const std::vector<std::string> arguments{"-P", script.string()};
    auto process = ChildProcess::start(RTX_TEST_CMAKE, arguments,
                                       {.readOutput = true,
                                        .input = "not read by anybody",
                                        .workingDirectory = folder,
                                        .environment = std::move(variables)});
    REQUIRE(process);
    CHECK(readAll(*process).contains("all as wanted"));
    CHECK(waitFor(*process) == 0);
    std::filesystem::remove_all(folder);
}

TEST_CASE("waiting for the output of a child process ends", "[process]") {
    auto process = ChildProcess::start(
        RTX_TEST_CMAKE, std::vector<std::string>{"-E", "sleep", "60"}, {.readOutput = true});
    REQUIRE(process);
    std::array<char, 8> buffer{};
    const auto late = process->read(
        buffer,
        {.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{50}, .stop = {}});
    CHECK_FALSE(late);
    std::stop_source stop;
    stop.request_stop();
    CHECK_FALSE(process->read(
        buffer, {.deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60},
                 .stop = stop.get_token()}));
    CHECK_FALSE(rtx::core::findProgram("rtx-no-such-program"));
    const std::string tooLong(ChildProcess::kLongestInput + 1, 'x');
    CHECK_FALSE(ChildProcess::start(RTX_TEST_CMAKE, {}, {.input = tooLong}));
}
