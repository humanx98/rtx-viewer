#include "claude/claude_code.hpp"
#include "claude/protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

using namespace rtx::claude;
using Problem = Agent::Problem;

namespace {

Question question(std::string text) {
    return {.text = std::move(text),
            .instructions = "rules",
            .model = "haiku",
            .conversation = "00000000-0000-4000-8000-000000000000",
            .begins = true,
            .port = 1234,
            .key = "secret"};
}

std::string after(const std::vector<std::string>& list, std::string_view option) {
    const auto found = std::ranges::find(list, option);
    REQUIRE(found != list.end());
    REQUIRE(found + 1 != list.end());
    return *(found + 1);
}

std::unique_ptr<Agent> fakeClaude(std::chrono::seconds silence = std::chrono::seconds{60}) {
    return createClaudeCode(
        {.program = RTX_FAKE_CLAUDE,
         .workingDirectory = std::filesystem::temp_directory_path() / "rtx-viewer-claude-test",
         .longestSilence = silence});
}

// Waits for the end of the question; `seen` gets the events before it.
Agent::Event endOf(Agent& agent, std::vector<Agent::Event>& seen) {
    for (int i = 0; i < 2000; ++i) {
        while (auto event = agent.takeEvent()) {
            if (std::holds_alternative<Agent::Answered>(*event) ||
                std::holds_alternative<Agent::Failed>(*event)) {
                return std::move(*event);
            }
            seen.push_back(std::move(*event));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    CHECK(false);  // no end
    return Agent::Failed{};
}

Agent::Event askFake(std::string text) {
    const auto agent = fakeClaude();
    std::vector<Agent::Event> seen;
    agent->ask(question(std::move(text)));
    return endOf(*agent, seen);
}

}  // namespace

TEST_CASE("Claude Code gets only the tools of the viewer", "[claude]") {
    auto wanted = question("hi");
    const auto list = arguments(wanted);
    CHECK(after(list, "--tools").empty());
    CHECK(after(list, "--allowedTools") == "mcp__viewer__*");
    CHECK(after(list, "--permission-mode") == "dontAsk");
    CHECK(after(list, "--setting-sources").empty());
    CHECK(std::ranges::contains(list, "--strict-mcp-config"));
    CHECK(std::ranges::contains(list, "--restricted"));
    CHECK_FALSE(std::ranges::contains(list, "--bare"));
    CHECK_FALSE(std::ranges::contains(list, "--dangerously-skip-permissions"));
    CHECK(after(list, "--mcp-config") ==
          R"({"mcpServers":{"viewer":{"type":"http","url":"http://127.0.0.1:1234/mcp",)"
          R"("headers":{"Authorization":"Bearer ${RTX_VIEWER_MCP_KEY}"}}}})");
    CHECK(after(list, "--session-id") == wanted.conversation);
    CHECK(after(list, "--system-prompt").ends_with("rules"));
    for (const std::string& argument : list) {
        CHECK_FALSE(argument.contains("secret"));  // visible to other programs
        CHECK(argument != "hi");
    }
    wanted.begins = false;
    CHECK(after(arguments(wanted), "--resume") == wanted.conversation);
}

TEST_CASE("Nothing in the environment can choose another way of paying", "[claude]") {
    const auto list = childEnvironment({"PATH=x", "ANTHROPIC_API_KEY=k", "anthropic_auth_token=k",
                                        "ANTHROPIC_BASE_URL=u", "CLAUDE_CODE_USE_BEDROCK=1",
                                        "CLAUDE_CODE_OAUTH_TOKEN=t", "Claude_Config_Dir=d",
                                        "AWS_BEARER_TOKEN_BEDROCK=b", "RTX_VIEWER_MCP_KEY=old"},
                                       "new");
    CHECK(std::ranges::contains(list, "PATH=x"));
    CHECK(std::ranges::contains(list, "Claude_Config_Dir=d"));
    CHECK(std::ranges::contains(list, "RTX_VIEWER_MCP_KEY=new"));
    for (const std::string_view gone :
         {"ANTHROPIC_API_KEY=k", "anthropic_auth_token=k", "ANTHROPIC_BASE_URL=u",
          "CLAUDE_CODE_USE_BEDROCK=1", "CLAUDE_CODE_OAUTH_TOKEN=t", "AWS_BEARER_TOKEN_BEDROCK=b",
          "RTX_VIEWER_MCP_KEY=old"}) {
        CHECK_FALSE(std::ranges::contains(list, gone));
    }
}

TEST_CASE("Only a login with a subscription is used", "[claude]") {
    const auto good =
        parseLogin(R"({"loggedIn":true,"authMethod":"claude.ai","apiProvider":"firstParty",)"
                   R"("subscriptionType":"max"})");
    REQUIRE(std::holds_alternative<std::string>(good));
    CHECK(std::get<std::string>(good) == "max");
    const auto problem = [](std::string_view output) {
        return std::get<Agent::Failed>(parseLogin(output)).problem;
    };
    CHECK(problem(R"({"loggedIn":false,"authMethod":"none"})") == Problem::NotSignedIn);
    CHECK(problem(R"({"loggedIn":true,"authMethod":"api_key","apiProvider":"firstParty"})") ==
          Problem::NotSignedIn);
    CHECK(problem(R"({"loggedIn":true,"authMethod":"claude.ai","apiProvider":"bedrock"})") ==
          Problem::NotSignedIn);
    CHECK(problem("unknown command") == Problem::Other);
}

TEST_CASE("The lines of Claude Code", "[claude]") {
    const auto begun = [](std::string_view rest) {
        return std::get<Begun>(parseLine(
            std::string{R"({"type":"system","subtype":"init","model":"m",)"}.append(rest) + "}"));
    };
    CHECK(begun(R"("apiKeySource":"none","tools":["mcp__viewer__move"])").problem.empty());
    CHECK(begun(R"("apiKeySource":"none","tools":["mcp__viewer__move","Read"])")
              .problem.contains("Read"));
    CHECK(begun(R"("apiKeySource":"none","tools":["mcp__other__move"])").problem.contains("other"));
    CHECK_FALSE(begun(R"("apiKeySource":"none","tools":[])").problem.empty());
    CHECK_FALSE(begun(R"("apiKeySource":"none")").problem.empty());
    CHECK(begun(R"("apiKeySource":"ANTHROPIC_API_KEY","tools":["mcp__viewer__move"])")
              .problem.contains("ANTHROPIC_API_KEY"));
    CHECK_FALSE(begun(R"("tools":["mcp__viewer__move"])").problem.empty());

    CHECK(std::get<LimitNotice>(
              parseLine(R"({"type":"rate_limit_event","rate_limit_info":{"resetsAt":1700000000}})"))
              .resetsAt == 1700000000);
    CHECK(std::get<LimitNotice>(
              parseLine(R"({"type":"rate_limit_event","rate_limit_info":{"isUsingOverage":true}})"))
              .paidUsage);
    CHECK(std::holds_alternative<Ignored>(parseLine("")));
    CHECK(std::holds_alternative<Ignored>(parseLine("warning: x")));
    CHECK(std::holds_alternative<Ignored>(parseLine(R"({"type":"assistant","message":{}})")));
    const auto refused = std::get<Refused>(parseLine(
        R"({"type":"assistant","error":"rate_limit","message":{"content":[{"text":"no"}]}})"));
    CHECK(refused.kind == "rate_limit");
    CHECK(refused.text == "no");
    CHECK(std::get<Finished>(parseLine(R"({"type":"result","subtype":"error_max_turns"})")).error);
}

TEST_CASE("Failures say what to do", "[claude]") {
    const auto message = [](std::string kind, bool retried = false) {
        return explain({.refused = Refused{.kind = std::move(kind), .text = "original"},
                        .resetsAt = 1'700'000'000,
                        .retried = retried,
                        .result = {},
                        .errorOutput = {}});
    };
    CHECK(message("authentication_failed").problem == Problem::NotSignedIn);
    CHECK(message("authentication_failed").message.contains("/login"));
    CHECK(message("rate_limit").message.contains("again on"));
    CHECK(message("server_error", true).message.contains("internet"));
    CHECK(message("server_error").message.contains("original"));
    CHECK(message("model_not_found").message.contains("another one"));
    const auto unknown = explain({.refused = {},
                                  .resetsAt = {},
                                  .retried = false,
                                  .result = {},
                                  .errorOutput = "No conversation found with session ID: 1"});
    CHECK(unknown.problem == Problem::UnknownConversation);
}

TEST_CASE("A message goes through the process and back", "[claude][process]") {
    const auto agent = fakeClaude();
    std::vector<Agent::Event> seen;
    agent->ask(question("Привіт"));
    const auto end = endOf(*agent, seen);
    REQUIRE(std::holds_alternative<Agent::Answered>(end));
    CHECK(std::get<Agent::Answered>(end).text == "Готово.");
    REQUIRE(seen.size() == 5);
    CHECK(std::get<Agent::LoginChecked>(seen[0]).plan == "max");
    CHECK(std::get<Agent::Started>(seen[1]).model == "claude-test");
    CHECK(std::get<Agent::Text>(seen[3]).text == "Гото");
    CHECK(std::get<Agent::Text>(seen[4]).text == "Готово.");

    // The login is checked once, until it is forgotten.
    seen.clear();
    agent->ask(question("Привіт"));
    (void)endOf(*agent, seen);
    CHECK(std::holds_alternative<Agent::Started>(seen[0]));
    agent->forgetLogin();
    seen.clear();
    agent->ask(question("Привіт"));
    (void)endOf(*agent, seen);
    CHECK(std::holds_alternative<Agent::LoginChecked>(seen[0]));
}

TEST_CASE("A process that could do more or would cost money is ended", "[claude][process]") {
    const auto start = std::chrono::steady_clock::now();
    CHECK(std::get<Agent::Failed>(askFake("foreign tool")).message.contains("Bash"));
    CHECK(std::get<Agent::Failed>(askFake("paid")).message.contains("paid"));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{30});
}

TEST_CASE("A process that breaks is explained", "[claude][process]") {
    CHECK(std::get<Agent::Failed>(askFake("crash")).message.contains("something broke"));

    const auto silent = fakeClaude(std::chrono::seconds{1});
    std::vector<Agent::Event> seen;
    silent->ask(question("hang"));
    CHECK(std::get<Agent::Failed>(endOf(*silent, seen)).message.contains("long time"));

    const auto missing = createClaudeCode(
        {.program = "rtx-no-such-program",
         .workingDirectory = std::filesystem::temp_directory_path() / "rtx-viewer-claude-test"});
    missing->ask(question("hi"));
    CHECK(std::holds_alternative<Agent::Failed>(endOf(*missing, seen)));
}

TEST_CASE("Cancelling and closing do not wait for the process", "[claude][process]") {
    auto agent = fakeClaude();
    agent->ask(question("hang"));
    std::this_thread::sleep_for(std::chrono::milliseconds{500});
    const auto start = std::chrono::steady_clock::now();
    agent->cancel();
    CHECK_FALSE(agent->takeEvent());
    std::vector<Agent::Event> seen;
    agent->ask(question("next"));
    CHECK(std::holds_alternative<Agent::Answered>(endOf(*agent, seen)));
    agent->ask(question("hang"));
    std::this_thread::sleep_for(std::chrono::milliseconds{300});
    agent.reset();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{20});
}

TEST_CASE("The process does not see keys of the viewer's environment", "[claude][process]") {
#ifdef _WIN32
    REQUIRE(_putenv_s("ANTHROPIC_API_KEY", "not-a-real-key") == 0);
#else
    REQUIRE(setenv("ANTHROPIC_API_KEY", "not-a-real-key", 1) == 0);
#endif
    CHECK(std::get<Agent::Answered>(askFake("key")).text == "clean");
#ifdef _WIN32
    (void)_putenv_s("ANTHROPIC_API_KEY", "");
#else
    (void)unsetenv("ANTHROPIC_API_KEY");
#endif
}
