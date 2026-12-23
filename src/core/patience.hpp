#pragma once

#include <chrono>
#include <stop_token>

namespace rtx::core {

// When to give up waiting.
struct Patience {
    std::chrono::steady_clock::time_point deadline;
    std::stop_token stop;

    [[nodiscard]] bool over() const {
        return stop.stop_requested() || std::chrono::steady_clock::now() >= deadline;
    }
};

}  // namespace rtx::core
