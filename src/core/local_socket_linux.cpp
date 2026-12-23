// Linux implementation of core/local_socket.hpp.

#include "core/local_socket.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <format>
#include <string>
#include <system_error>
#include <utility>

namespace rtx::core {

namespace {

constexpr int kPollMilliseconds = 50;

[[nodiscard]] int toSocket(std::uintptr_t handle) noexcept {
    return static_cast<int>(handle);
}
[[nodiscard]] std::uintptr_t fromSocket(int socket) noexcept {
    return static_cast<std::uintptr_t>(static_cast<std::intptr_t>(socket));  // -1 is kNone
}
[[nodiscard]] bool wouldBlock() noexcept {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}
[[nodiscard]] bool inProgress() noexcept {
    return errno == EINPROGRESS || errno == EINTR;
}

[[nodiscard]] std::unexpected<Error> failed(std::string_view what) {
    return makeError(
        ErrorCode::Network,
        std::format("{}: {}", what, std::error_code{errno, std::system_category()}.message()));
}

[[nodiscard]] sockaddr_in loopback(std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return address;
}

// Waits until the socket is ready for `events`.
[[nodiscard]] std::expected<void, Error> waitFor(std::uintptr_t handle, short events,
                                                 const Patience& patience) {
    while (!patience.over()) {
        pollfd entry{.fd = toSocket(handle), .events = events, .revents = 0};
        const int ready = ::poll(&entry, 1, kPollMilliseconds);
        if (ready > 0) {
            return {};
        }
        if (ready < 0 && errno != EINTR) {
            return failed("Waiting for the connection failed");
        }
    }
    return makeError(ErrorCode::Network,
                     patience.stop.stop_requested() ? "Stopped" : "No answer in time");
}

}  // namespace

std::expected<LocalSocket, Error> LocalSocket::connect(std::uint16_t port,
                                                       const Patience& patience) {
    LocalSocket created{fromSocket(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP))};
    if (created.handle_ == kNone) {
        return failed("Cannot create a socket");
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    if (::fcntl(toSocket(created.handle_), F_SETFL, O_NONBLOCK) != 0) {
        return failed("Cannot set up a socket");
    }
    const sockaddr_in address = loopback(port);
    if (::connect(toSocket(created.handle_), reinterpret_cast<const sockaddr*>(&address),
                  sizeof(address)) != 0) {
        if (!inProgress()) {
            return failed("Cannot connect");
        }
        if (auto ready = waitFor(created.handle_, POLLOUT, patience); !ready) {
            return std::unexpected(std::move(ready.error()));
        }
        int error = 0;
        socklen_t size = sizeof(error);
        if (::getsockopt(toSocket(created.handle_), SOL_SOCKET, SO_ERROR,
                         reinterpret_cast<void*>(&error), &size) != 0 ||
            error != 0) {
            return makeError(ErrorCode::Network,
                             std::format("Cannot connect: {}",
                                         std::error_code{error, std::system_category()}.message()));
        }
    }
    return created;
}

std::expected<std::uint16_t, Error> LocalSocket::freePort() {
    const LocalSocket probe{fromSocket(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP))};
    if (probe.handle_ == kNone) {
        return failed("Cannot create a socket");
    }
    sockaddr_in address = loopback(0);
    socklen_t size = sizeof(address);
    if (::bind(toSocket(probe.handle_), reinterpret_cast<const sockaddr*>(&address),
               sizeof(address)) != 0 ||
        ::getsockname(toSocket(probe.handle_), reinterpret_cast<sockaddr*>(&address), &size) != 0) {
        return failed("Cannot find a free port");
    }
    return ntohs(address.sin_port);
}

LocalSocket::LocalSocket(LocalSocket&& other) noexcept
    : handle_(std::exchange(other.handle_, kNone)) {}

LocalSocket& LocalSocket::operator=(LocalSocket&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = std::exchange(other.handle_, kNone);
    }
    return *this;
}

LocalSocket::~LocalSocket() {
    close();
}

void LocalSocket::close() noexcept {
    if (handle_ != kNone) {
        ::close(toSocket(handle_));
        handle_ = kNone;
    }
}

std::expected<void, Error> LocalSocket::send(std::string_view data,
                                             const Patience& patience) const {
    while (!data.empty()) {
        if (auto ready = waitFor(handle_, POLLOUT, patience); !ready) {
            return ready;
        }
        const auto sent = ::send(toSocket(handle_), data.data(), data.size(), MSG_NOSIGNAL);
        if (sent > 0) {
            data.remove_prefix(static_cast<std::size_t>(sent));
        } else if (!wouldBlock()) {
            return failed("Sending failed");
        }
    }
    return {};
}

std::expected<std::size_t, Error> LocalSocket::receive(std::span<char> buffer,
                                                       const Patience& patience) const {
    while (true) {
        if (auto ready = waitFor(handle_, POLLIN, patience); !ready) {
            return std::unexpected(std::move(ready.error()));
        }
        const auto size = ::recv(toSocket(handle_), buffer.data(), buffer.size(), 0);
        if (size >= 0) {
            return static_cast<std::size_t>(size);
        }
        if (!wouldBlock()) {
            return failed("Receiving failed");
        }
    }
}

std::expected<LocalListener, Error> LocalListener::open(std::uint16_t port) {
    LocalSocket socket{
        fromSocket(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_TCP))};
    if (socket.handle_ == LocalSocket::kNone) {
        return failed("Cannot create a socket");
    }
    // Allows a port with closed connections of the last run, but not one that is in use.
    const int reuse = 1;
    sockaddr_in address = loopback(port);
    socklen_t size = sizeof(address);
    const int handle = toSocket(socket.handle_);
    if (::setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0 ||
        ::bind(handle, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
        ::listen(handle, SOMAXCONN) != 0 ||
        ::getsockname(handle, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
        return failed(std::format("Cannot listen on port {}", port));
    }
    return LocalListener{std::move(socket), ntohs(address.sin_port)};
}

std::expected<LocalSocket, Error> LocalListener::accept(const Patience& patience) const {
    while (true) {
        if (auto ready = waitFor(socket_.handle_, POLLIN, patience); !ready) {
            return std::unexpected(std::move(ready.error()));
        }
        LocalSocket accepted{fromSocket(
            ::accept4(toSocket(socket_.handle_), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK))};
        if (accepted.handle_ != LocalSocket::kNone) {
            return accepted;
        }
        if (!wouldBlock() && errno != ECONNABORTED) {
            return failed("Cannot accept a connection");
        }
    }
}

}  // namespace rtx::core
