#pragma once

#include <cstdio>
#include <cstdlib>
#include <format>
#include <print>
#include <string_view>
#include <utility>

namespace rtx::core {

// Minimal logging on top of std::print (the project's baseline logging facility).

template <class... Args>
void logInfo(std::format_string<Args...> fmt, Args&&... args) {
    std::println(stderr, "[info ] {}", std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void logWarn(std::format_string<Args...> fmt, Args&&... args) {
    std::println(stderr, "[warn ] {}", std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void logError(std::format_string<Args...> fmt, Args&&... args) {
    std::println(stderr, "[error] {}", std::format(fmt, std::forward<Args>(args)...));
}

// Unrecoverable state (out of memory, lost device, broken invariant): log the cause and exit.
[[noreturn]] inline void fatal(std::string_view message) {
    std::println(stderr, "[fatal] {}", message);
    std::fflush(stderr);
    std::abort();
}

}  // namespace rtx::core
