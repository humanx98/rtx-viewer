// Windows implementation of core/local_socket.hpp.

#include "core/local_socket.hpp"

// clang-format off
#include <winsock2.h>  // before windows.h
#include <ws2tcpip.h>
// clang-format on

#include <algorithm>
#include <format>
#include <string>
#include <system_error>
#include <utility>

namespace rtx::core {

namespace {

constexpr int kPollMilliseconds = 50;
constexpr int kLargestPart = 1 << 20;

[[nodiscard]] SOCKET toSocket(std::uintptr_t handle) noexcept {
    return static_cast<SOCKET>(handle);
}
[[nodiscard]] std::uintptr_t fromSocket(SOCKET socket) noexcept {
    return socket;  // INVALID_SOCKET is kNone
}
[[nodiscard]] bool wouldBlock() noexcept {
    return ::WSAGetLastError() == WSAEWOULDBLOCK;
}
[[nodiscard]] bool inProgress() noexcept {
    return wouldBlock();
}

// Winsock stays loaded until the process ends.
[[nodiscard]] int startWinsock() {
    static const int kError = [] {
        WSADATA data{};
        return ::WSAStartup(MAKEWORD(2, 2), &data);
    }();
    return kError;
}

[[nodiscard]] std::unexpected<Error> failed(std::string_view what) {
    return makeError(
        ErrorCode::Network,
        std::format("{}: {}", what,
                    std::error_code{::WSAGetLastError(), std::system_category()}.message()));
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
        const int ready = ::WSAPoll(&entry, 1, kPollMilliseconds);
        if (ready > 0) {
            return {};
        }
        if (ready < 0) {
            return failed("Waiting for the connection failed");
        }
    }
    return makeError(ErrorCode::Network,
                     patience.stop.stop_requested() ? "Stopped" : "No answer in time");
}

}  // namespace

std::expected<LocalSocket, Error> LocalSocket::connect(std::uint16_t port,
                                                       const Patience& patience) {
    if (const int error = startWinsock(); error != 0) {
        return makeError(ErrorCode::Network, std::format("Winsock error {}", error));
    }
    LocalSocket created{fromSocket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP))};
    if (created.handle_ == kNone) {
        return failed("Cannot create a socket");
    }
    u_long nonBlocking = 1;
    if (::ioctlsocket(toSocket(created.handle_), FIONBIO, &nonBlocking) != 0) {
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
        int size = sizeof(error);
        if (::getsockopt(toSocket(created.handle_), SOL_SOCKET, SO_ERROR,
                         reinterpret_cast<char*>(&error), &size) != 0 ||
            error != 0) {
            return makeError(ErrorCode::Network,
                             std::format("Cannot connect: {}",
                                         std::error_code{error, std::system_category()}.message()));
        }
    }
    return created;
}

std::expected<std::uint16_t, Error> LocalSocket::freePort() {
    if (const int error = startWinsock(); error != 0) {
        return makeError(ErrorCode::Network, std::format("Winsock error {}", error));
    }
    const LocalSocket probe{fromSocket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP))};
    if (probe.handle_ == kNone) {
        return failed("Cannot create a socket");
    }
    sockaddr_in address = loopback(0);
    int size = sizeof(address);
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
        ::closesocket(toSocket(handle_));
        handle_ = kNone;
    }
}

std::expected<void, Error> LocalSocket::send(std::string_view data,
                                             const Patience& patience) const {
    while (!data.empty()) {
        if (auto ready = waitFor(handle_, POLLOUT, patience); !ready) {
            return ready;
        }
        // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage): the size follows
        const char* const begin = data.data();
        const auto sent =
            ::send(toSocket(handle_), begin,
                   static_cast<int>(std::min<std::size_t>(data.size(), kLargestPart)), 0);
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
        const auto size =
            ::recv(toSocket(handle_), buffer.data(),
                   static_cast<int>(std::min<std::size_t>(buffer.size(), kLargestPart)), 0);
        if (size >= 0) {
            return static_cast<std::size_t>(size);
        }
        if (!wouldBlock()) {
            return failed("Receiving failed");
        }
    }
}

std::expected<LocalListener, Error> LocalListener::open(std::uint16_t port) {
    if (const int error = startWinsock(); error != 0) {
        return makeError(ErrorCode::Network, std::format("Winsock error {}", error));
    }
    LocalSocket socket{fromSocket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP))};
    if (socket.handle_ == LocalSocket::kNone) {
        return failed("Cannot create a socket");
    }
    // Without this another program could listen on the same port and read the keys.
    const BOOL exclusive = TRUE;
    u_long nonBlocking = 1;
    sockaddr_in address = loopback(port);
    int size = sizeof(address);
    const SOCKET handle = toSocket(socket.handle_);
    if (::setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                     reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0 ||
        ::ioctlsocket(handle, FIONBIO, &nonBlocking) != 0 ||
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
        LocalSocket accepted{fromSocket(::accept(toSocket(socket_.handle_), nullptr, nullptr))};
        if (accepted.handle_ != LocalSocket::kNone) {
            u_long nonBlocking = 1;
            if (::ioctlsocket(toSocket(accepted.handle_), FIONBIO, &nonBlocking) != 0) {
                return failed("Cannot set up a connection");
            }
            return accepted;
        }
        if (!wouldBlock()) {
            return failed("Cannot accept a connection");
        }
    }
}

}  // namespace rtx::core
