#include "core/local_http.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <system_error>

namespace rtx::core {

namespace {

constexpr std::size_t kLargestAnswer = std::size_t{8} * 1024 * 1024;
constexpr std::string_view kLineEnd = "\r\n";

[[nodiscard]] std::unexpected<Error> broken() {
    return makeError(ErrorCode::Network, "The answer of the server is incomplete");
}

[[nodiscard]] std::optional<std::size_t> number(std::string_view text, int base) {
    std::size_t value = 0;
    const char* const begin = text.data();
    const auto [end, error] = std::from_chars(begin, begin + text.size(), value, base);
    if (error != std::errc{} || end == begin) {
        return std::nullopt;
    }
    return value;
}

// The value of a header, by its name in lowercase.
[[nodiscard]] std::optional<std::string_view> header(std::string_view head, std::string_view name) {
    while (!head.empty()) {
        const std::size_t end = std::min(head.find(kLineEnd), head.size());
        const std::string_view line = head.substr(0, end);
        head.remove_prefix(std::min(end + kLineEnd.size(), head.size()));
        const std::size_t colon = line.find(':');
        if (colon != name.size() ||
            !std::ranges::equal(line.substr(0, colon), name, {}, [](char c) {
                return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            })) {
            continue;
        }
        const std::size_t start = line.find_first_not_of(' ', colon + 1);
        return start == std::string_view::npos ? std::string_view{} : line.substr(start);
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::string> joinChunks(std::string_view text) {
    std::string body;
    while (true) {
        const std::size_t end = text.find(kLineEnd);
        const auto size = number(text.substr(0, end), 16);
        if (end == std::string_view::npos || !size) {
            return std::nullopt;
        }
        text.remove_prefix(end + kLineEnd.size());
        if (*size == 0) {
            return body;
        }
        if (text.size() < kLineEnd.size() || *size > text.size() - kLineEnd.size()) {
            return std::nullopt;
        }
        body += text.substr(0, *size);
        text.remove_prefix(*size + kLineEnd.size());
    }
}

}  // namespace

std::string formatHttpRequest(const HttpRequest& request) {
    std::string text =
        std::format("{} {} HTTP/1.1\r\nHost: 127.0.0.1:{}\r\nConnection: close\r\n",
                    request.body.empty() ? "GET" : "POST", request.path, request.port);
    if (!request.key.empty()) {
        text += std::format("Authorization: Bearer {}\r\n", request.key);
    }
    if (!request.body.empty()) {
        text += std::format("Content-Type: application/json\r\nContent-Length: {}\r\n",
                            request.body.size());
    }
    return text + "\r\n" + request.body;
}

std::expected<HttpResponse, Error> parseHttpResponse(std::string_view text) {
    constexpr std::string_view kVersion = "HTTP/1.";
    const std::size_t headEnd = text.find("\r\n\r\n");
    if (!text.starts_with(kVersion) || headEnd == std::string_view::npos) {
        return broken();
    }
    const std::size_t lineEnd = text.find(kLineEnd);
    const auto status = number(text.substr(0, lineEnd).substr(kVersion.size() + 2), 10);
    const std::string_view head =
        lineEnd == headEnd ? std::string_view{} : text.substr(lineEnd + 2, headEnd - lineEnd - 2);
    std::string_view body = text.substr(headEnd + 4);
    if (!status) {
        return broken();
    }
    HttpResponse response{.status = static_cast<int>(*status), .body = {}};
    if (const auto encoding = header(head, "transfer-encoding"); encoding == "chunked") {
        auto joined = joinChunks(body);
        if (!joined) {
            return broken();
        }
        response.body = std::move(*joined);
        return response;
    }
    if (const auto length = header(head, "content-length"); length) {
        const auto size = number(*length, 10);
        if (!size || body.size() < *size) {
            return broken();
        }
        body = body.substr(0, *size);
    }
    response.body = body;
    return response;
}

std::expected<HttpResponse, Error> sendHttp(const HttpRequest& request, const Patience& patience) {
    auto socket = LocalSocket::connect(request.port, patience);
    if (!socket) {
        return std::unexpected(std::move(socket.error()));
    }
    if (auto sent = socket->send(formatHttpRequest(request), patience); !sent) {
        return std::unexpected(std::move(sent.error()));
    }
    std::string answer;
    std::array<char, 16384> buffer{};
    while (true) {
        const auto size = socket->receive(buffer, patience);
        if (!size) {
            return std::unexpected(size.error());
        }
        if (*size == 0) {
            return parseHttpResponse(answer);
        }
        answer.append(buffer.data(), *size);
        if (answer.size() > kLargestAnswer) {
            return makeError(ErrorCode::Network, "The answer of the server is too long");
        }
    }
}

std::expected<HttpCall, HttpResponse> parseHttpHead(std::string_view head, std::size_t& bodySize) {
    const auto refuse = [](int status) {
        return std::unexpected(HttpResponse{.status = status, .body = {}});
    };
    const std::size_t lineEnd = std::min(head.find(kLineEnd), head.size());
    const std::string_view line = head.substr(0, lineEnd);
    const std::size_t methodEnd = line.find(' ');
    const std::size_t pathEnd = line.rfind(' ');
    if (methodEnd == std::string_view::npos || pathEnd == methodEnd ||
        !line.substr(pathEnd + 1).starts_with("HTTP/1.")) {
        return refuse(400);
    }
    head.remove_prefix(std::min(lineEnd + kLineEnd.size(), head.size()));
    HttpCall call{.method = std::string{line.substr(0, methodEnd)},
                  .path = std::string{line.substr(methodEnd + 1, pathEnd - methodEnd - 1)},
                  .host = std::string{header(head, "host").value_or("")},
                  .origin = {},
                  .key = {},
                  .body = {}};
    if (const auto origin = header(head, "origin"); origin) {
        call.origin = std::string{*origin};
    }
    constexpr std::string_view kBearer = "Bearer ";
    if (const auto key = header(head, "authorization"); key && key->starts_with(kBearer)) {
        call.key = key->substr(kBearer.size());
    }
    bodySize = 0;
    if (const auto length = header(head, "content-length"); length) {
        const auto size = number(*length, 10);
        if (!size) {
            return refuse(400);
        }
        bodySize = *size;
    } else if (header(head, "transfer-encoding")) {
        return refuse(411);
    }
    return call;
}

std::expected<HttpCall, HttpResponse> receiveHttp(const LocalSocket& socket,
                                                  const Patience& patience) {
    constexpr std::size_t kLargestHead = std::size_t{16} * 1024;
    constexpr std::size_t kLargestBody = std::size_t{1024} * 1024;
    constexpr std::string_view kHeadEnd = "\r\n\r\n";
    const auto refuse = [](int status) {
        return std::unexpected(HttpResponse{.status = status, .body = {}});
    };
    std::string text;
    std::array<char, 16384> buffer{};
    std::expected<HttpCall, HttpResponse> call;
    std::size_t headEnd = std::string::npos;
    std::size_t bodySize = 0;
    while (true) {
        if (headEnd == std::string::npos) {
            headEnd = text.find(kHeadEnd);
            if (headEnd == std::string::npos && text.size() > kLargestHead) {
                return refuse(431);
            }
            if (headEnd != std::string::npos) {
                call = parseHttpHead(std::string_view{text}.substr(0, headEnd), bodySize);
                if (!call) {
                    return call;
                }
                if (bodySize > kLargestBody) {
                    return refuse(413);
                }
            }
        }
        if (headEnd != std::string::npos && text.size() - headEnd - kHeadEnd.size() >= bodySize) {
            call->body = text.substr(headEnd + kHeadEnd.size(), bodySize);
            return call;
        }
        const auto size = socket.receive(buffer, patience);
        if (!size || *size == 0) {
            return refuse(0);
        }
        text.append(buffer.data(), *size);
    }
}

std::string formatHttpResponse(const HttpResponse& response) {
    std::string text =
        std::format("HTTP/1.1 {} {}\r\nConnection: close\r\nContent-Length: {}\r\n",
                    response.status, response.status < 400 ? "OK" : "Error", response.body.size());
    if (!response.body.empty()) {
        text += "Content-Type: application/json\r\n";
    }
    return text + "\r\n" + response.body;
}

}  // namespace rtx::core
