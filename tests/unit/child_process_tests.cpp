#include "core/child_process.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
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
