// Behaves like Claude Code as far as the unit tests need it; the message chooses how it ends.
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>

namespace {

void line(std::string_view text) {
    std::cout << text << '\n' << std::flush;
}

void begin(std::string_view tool) {
    std::cout << R"({"type":"system","subtype":"init","model":"claude-test","apiKeySource":"none",)"
              << R"("tools":[")" << tool << R"("]})" << '\n'
              << std::flush;
}

void hang() {
    std::this_thread::sleep_for(std::chrono::minutes{2});
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view{argv[1]} == "auth") {
        line(R"({"loggedIn":true,"authMethod":"claude.ai","apiProvider":"firstParty",)"
             R"("subscriptionType":"max"})");
        return 0;
    }
    const std::string message{std::istreambuf_iterator<char>{std::cin}, {}};
    if (message == "foreign tool") {
        begin("Bash");
        hang();
    }
    begin("mcp__viewer__move");
    if (message == "hang") {
        hang();
    }
    if (message == "paid") {
        line(R"({"type":"rate_limit_event","rate_limit_info":{"isUsingOverage":true}})");
        hang();
    }
    if (message == "crash") {
        std::cerr << "something broke\n";
        return 3;
    }
    if (message == "key") {
        // NOLINTNEXTLINE(concurrency-mt-unsafe)
        const bool clean = std::getenv("ANTHROPIC_API_KEY") == nullptr &&
                           std::getenv("RTX_VIEWER_MCP_KEY") != nullptr;
        line(clean ? R"({"type":"result","subtype":"success","is_error":false,"result":"clean"})"
                   : R"({"type":"result","subtype":"success","is_error":false,"result":"dirty"})");
        return 0;
    }
    line(R"({"type":"stream_event","event":{"type":"content_block_start",)"
         R"("content_block":{"type":"text","text":""}}})");
    line(R"({"type":"stream_event","event":{"type":"content_block_delta",)"
         R"("delta":{"type":"text_delta","text":"Гото"}}})");
    line(R"({"type":"stream_event","event":{"type":"content_block_delta",)"
         R"("delta":{"type":"text_delta","text":"во."}}})");
    line(R"({"type":"result","subtype":"success","is_error":false,"result":"Готово."})");
    return 0;
}
