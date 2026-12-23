#pragma once

#include "core/error.hpp"
#include "core/local_socket.hpp"

#include <cstdint>
#include <expected>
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

// The text of a request, and a complete answer from its text.
[[nodiscard]] std::string formatHttpRequest(const HttpRequest& request);
[[nodiscard]] std::expected<HttpResponse, Error> parseHttpResponse(std::string_view text);

}  // namespace rtx::core
