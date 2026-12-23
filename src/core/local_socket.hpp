#pragma once

#include "core/error.hpp"
#include "core/patience.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rtx::core {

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
    friend class LocalListener;
    explicit LocalSocket(std::uintptr_t handle) noexcept : handle_(handle) {}
    void close() noexcept;

    static constexpr std::uintptr_t kNone = ~std::uintptr_t{0};
    std::uintptr_t handle_{kNone};
};

// Accepts connections on 127.0.0.1. No other program can take the port while this object exists.
class LocalListener {
public:
    // Port 0: any free one.
    [[nodiscard]] static std::expected<LocalListener, Error> open(std::uint16_t port);

    [[nodiscard]] std::uint16_t port() const noexcept { return port_; }
    [[nodiscard]] std::expected<LocalSocket, Error> accept(const Patience& patience) const;

private:
    LocalListener(LocalSocket socket, std::uint16_t port) noexcept
        : socket_(std::move(socket)), port_(port) {}

    LocalSocket socket_;
    std::uint16_t port_{0};
};

}  // namespace rtx::core
