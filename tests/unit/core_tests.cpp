#include "core/base64.hpp"
#include "core/json.hpp"
#include "core/local_http.hpp"
#include "core/sha256.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>

using namespace rtx::core;

namespace {

std::string hash(std::string_view text, std::size_t part) {
    Sha256 sha;
    while (!text.empty()) {
        sha.update(std::as_bytes(std::span{text.substr(0, part)}));
        text = text.substr(std::min(part, text.size()));
    }
    return sha.finish();
}

}  // namespace

TEST_CASE("JSON values keep their types and order", "[json]") {
    const auto value = json::parse(
        R"( {"b": [1, -2.5e2, true, null], "a": "x\n\"\\\/\u0456\ud83d\ude00", "c": {}} )");
    REQUIRE(value);
    REQUIRE(value->object() != nullptr);
    CHECK(value->object()->front().first == "b");
    const auto& array = *value->find("b")->array();
    REQUIRE(array.size() == 4);
    CHECK(*array[0].number() == 1.0);
    CHECK(*array[1].number() == -250.0);
    CHECK(*array[2].boolean());
    CHECK(array[3].isNull());
    CHECK(*value->find("a")->string() == "x\n\"\\/і😀");
    CHECK(value->find("missing") == nullptr);
    CHECK(array[0].find("a") == nullptr);
    CHECK(array[0].string() == nullptr);
}

TEST_CASE("Broken JSON is an error", "[json]") {
    for (const std::string_view text :
         {"", "{", "[1,]", "{\"a\" 1}", "{\"a\":1} x", "\"open", "tru", "01", "1.", "-", "\"\\x\"",
          "\"\\u12\"", "\"line\nbreak\"", "nan"}) {
        INFO(text);
        CHECK_FALSE(json::parse(text));
    }
    CHECK_FALSE(json::parse(std::string(1000, '[')));
}

TEST_CASE("Half of a surrogate pair becomes the replacement character", "[json]") {
    CHECK(*json::parse(R"("a\ud800z")").value().string() == "a\xEF\xBF\xBDz");
}

TEST_CASE("Any text survives as a JSON string", "[json]") {
    const std::string text = "Підніми \"чайник\" \\ на\t0,75\n\x01";
    const auto back = json::parse(json::quote(text));
    REQUIRE(back);
    CHECK(*back->string() == text);
    CHECK(json::quote("a\xFFz") == "\"a\xEF\xBF\xBDz\"");
}

TEST_CASE("SHA-256 gives the published results", "[sha256]") {
    CHECK(hash("", 1) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hash("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string_view two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    for (const std::size_t part : {1U, 7U, 56U}) {
        CHECK(hash(two, part) ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    }
    const std::string million(1'000'000, 'a');
    CHECK(hash(million, 4099) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("The hash of a file can be stopped", "[sha256]") {
    const auto file = std::filesystem::temp_directory_path() /
                      ("rtx-viewer-hash-" + std::to_string(std::random_device{}()));
    std::ofstream(file, std::ios::binary) << "abc";
    CHECK(sha256OfFile(file, {}).value() == hash("abc", 3));
    std::stop_source stop;
    stop.request_stop();
    CHECK_FALSE(sha256OfFile(file, stop.get_token()));
    std::filesystem::remove(file);
    CHECK_FALSE(sha256OfFile(file, {}));
}

TEST_CASE("Requests have a key and a length only when needed", "[http]") {
    const std::string get =
        formatHttpRequest({.port = 8080, .path = "/health", .key = {}, .body = {}});
    CHECK(get.starts_with("GET /health HTTP/1.1\r\n"));
    CHECK_FALSE(get.contains("Authorization"));
    CHECK(get.ends_with("\r\n\r\n"));
    const std::string post =
        formatHttpRequest({.port = 8080, .path = "/v1", .key = "secret", .body = "{\"a\":\"і\"}"});
    CHECK(post.starts_with("POST /v1 HTTP/1.1\r\n"));
    CHECK(post.contains("Authorization: Bearer secret\r\n"));
    CHECK(post.contains("Content-Length: 10\r\n"));
    CHECK(post.ends_with("\r\n\r\n{\"a\":\"і\"}"));
}

TEST_CASE("Answers with a length, in chunks and up to the end", "[http]") {
    const auto plain = parseHttpResponse("HTTP/1.1 200 OK\r\ncontent-LENGTH: 2\r\n\r\nok");
    REQUIRE(plain);
    CHECK(plain->status == 200);
    CHECK(plain->body == "ok");
    const auto chunks =
        parseHttpResponse("HTTP/1.1 503 Busy\r\nTransfer-Encoding: "
                          "chunked\r\n\r\n3\r\nabc\r\nA\r\n0123456789\r\n0\r\n\r\n");
    REQUIRE(chunks);
    CHECK(chunks->status == 503);
    CHECK(chunks->body == "abc0123456789");
    CHECK(parseHttpResponse("HTTP/1.1 200 OK\r\n\r\nrest").value().body == "rest");
    for (const std::string_view text :
         {"", "HTTP/1.1 200 OK\r\n", "nonsense\r\n\r\n",
          "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nab",
          "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFFFFFFFFF\r\nabc"}) {
        INFO(text);
        CHECK_FALSE(parseHttpResponse(text));
    }
}

TEST_CASE("Nobody listens on a free port", "[http]") {
    const auto port = LocalSocket::freePort();
    REQUIRE(port);
    CHECK(*port != 0);
    const auto start = std::chrono::steady_clock::now();
    const auto reply = sendHttp({.port = *port, .path = "/", .key = {}, .body = {}},
                                {.deadline = start + std::chrono::milliseconds{500}, .stop = {}});
    CHECK_FALSE(reply);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
}

TEST_CASE("JSON is written as it was read", "[json]") {
    const std::string text = R"({"a":[1,0.5,-3e-07,true,null,"ї\"\n"],"b":{},"c":[]})";
    const auto value = json::parse(text);
    REQUIRE(value);
    const std::string written = json::format(*value);
    CHECK(written.starts_with(R"({"a":[1,0.5,-3e-07,true,null,)"));
    const auto again = json::parse(written);
    REQUIRE(again);
    CHECK(json::format(*again) == written);
    CHECK(json::format(json::Value{std::numeric_limits<double>::infinity()}) == "null");
    CHECK(json::format(json::Value{-0.0}) == "0");
}

TEST_CASE("Base64 gives the published results", "[base64]") {
    CHECK(rtx::core::base64("").empty());
    CHECK(rtx::core::base64("f") == "Zg==");
    CHECK(rtx::core::base64("fo") == "Zm8=");
    CHECK(rtx::core::base64("foo") == "Zm9v");
    CHECK(rtx::core::base64("foobar") == "Zm9vYmFy");
    CHECK(rtx::core::base64("\xFF\xFE") == "//4=");
}

TEST_CASE("Requests to the viewer are read", "[http]") {
    std::size_t size = 0;
    const auto call = parseHttpHead("POST /mcp HTTP/1.1\r\nHOST: 127.0.0.1:5\r\n"
                                    "Authorization: Bearer abc\r\nContent-Length: 7",
                                    size);
    REQUIRE(call);
    CHECK(call->method == "POST");
    CHECK(call->path == "/mcp");
    CHECK(call->host == "127.0.0.1:5");
    CHECK(call->key == "abc");
    CHECK_FALSE(call->origin);
    CHECK(size == 7);

    CHECK(parseHttpHead("GET / HTTP/1.1\r\nOrigin: null", size)->origin == "null");
    CHECK(size == 0);
    CHECK(parseHttpHead("", size).error().status == 400);
    CHECK(parseHttpHead("GET /", size).error().status == 400);
    CHECK(parseHttpHead("POST / HTTP/1.1\r\nContent-Length: x", size).error().status == 400);
    CHECK(parseHttpHead("POST / HTTP/1.1\r\nTransfer-Encoding: chunked", size).error().status ==
          411);
}
