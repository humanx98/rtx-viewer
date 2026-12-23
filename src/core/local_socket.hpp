#pragma once

#include "core/error.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <stop_token>
#include <string_view>

namespace rtx::core {

// When to give up.
struct Patience {
    std::chrono::steady_clock::time_point deadline;
    std::stop_token stop;

    [[nodiscard]] bool over() const {
        return stop.stop_requested() || std::chrono::steady_clock::now() >= deadline;
    }
};

// A TCP connection to a program on this machine (127.0.0.1). The calls wait, so it belongs on a
// worker thread; they notice a stop request within 50 ms.
class LocalSocket {
public:
    [[nodiscard]] static std::expected<LocalSocket, Error> connect(std::uint16_t port,
                                                                   const Patience& patience);
    // A port that is free now. Another program can take it before it is used.
    [[nodiscard]] static std::expected<std::uint16_t, Error> freePort();

    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;
    LocalSocket(LocalSocket&& other) noexcept;
    LocalSocket& operator=(LocalSocket&& other) noexcept;
    ~LocalSocket();

    [[nodiscard]] std::expected<void, Error> send(std::string_view data,
                                                  const Patience& patience) const;
    // Waits for data and returns its size; 0 at the end of the connection.
    [[nodiscard]] std::expected<std::size_t, Error> receive(std::span<char> buffer,
                                                            const Patience& patience) const;

private:
    explicit LocalSocket(std::uintptr_t handle) noexcept : handle_(handle) {}
    void close() noexcept;

    static constexpr std::uintptr_t kNone = ~std::uintptr_t{0};
    std::uintptr_t handle_{kNone};
};

}  // namespace rtx::core
