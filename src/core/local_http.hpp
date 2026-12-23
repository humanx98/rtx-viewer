#pragma once

#include "core/error.hpp"
#include "core/local_socket.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace rtx::core {

// The part of HTTP/1.1 that talking to a server on this machine needs: one request for each
// connection, answers that fit into memory.
struct HttpRequest {
    std::uint16_t port{0};
    std::string path;  // "/health"
    std::string key;   // sent as a bearer token; empty: none
    std::string body;  // JSON; empty: GET, otherwise POST
};

struct HttpResponse {
    int status{0};
    std::string body;
};

[[nodiscard]] std::expected<HttpResponse, Error> sendHttp(const HttpRequest& request,
                                                          const Patience& patience);

// --- Server side ---

// A request that somebody sent to the viewer. Empty: not in the request.
struct HttpCall {
    std::string method;
    std::string path;
    std::string host;
    std::optional<std::string> origin;
    std::string key;  // the bearer token
    std::string body;
};

// Reads one request. The error is the answer for one that cannot be read; status 0: the connection
// broke, there is nobody to answer.
[[nodiscard]] std::expected<HttpCall, HttpResponse> receiveHttp(const LocalSocket& socket,
                                                                const Patience& patience);

// Everything before the body, without the empty line; `bodySize` is the announced length.
[[nodiscard]] std::expected<HttpCall, HttpResponse> parseHttpHead(std::string_view head,
                                                                  std::size_t& bodySize);

// An answer with JSON or without content; the connection ends after it.
[[nodiscard]] std::string formatHttpResponse(const HttpResponse& response);

// The text of a request, and a complete answer from its text.
[[nodiscard]] std::string formatHttpRequest(const HttpRequest& request);
[[nodiscard]] std::expected<HttpResponse, Error> parseHttpResponse(std::string_view text);

}  // namespace rtx::core
