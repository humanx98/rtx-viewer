#include "assistant/claude_chat.hpp"
#include "assistant/responder.hpp"
#include "core/local_http.hpp"
#include "fake_mirror.hpp"
#include "fake_viewer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <deque>
#include <format>
#include <future>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace rtx::assistant;
namespace ops = rtx::operations;
namespace mcp = rtx::mcp;
using rtx::claude::Agent;
using State = ClaudeChat::State;

namespace {

// Answers when the test says so.
struct FakeAgent final : Agent {
    std::vector<rtx::claude::Question> questions;
    std::deque<Event> events;
    int cancelled{0};

    void ask(rtx::claude::Question question) override { questions.push_back(std::move(question)); }
    void cancel() override {
        ++cancelled;
        events.clear();
    }
    void forgetLogin() override {}
    std::optional<Event> takeEvent() override {
        if (events.empty()) {
            return std::nullopt;
        }
        Event event = std::move(events.front());
        events.pop_front();
        return event;
    }
};

struct Fixture {
    rtx::scene::Scene scene;
    FakeMirror mirror;
    rtx::scene::SceneEditor editor{scene, mirror};
    FakeViewer viewer;
    ops::SceneOperations operations{editor, viewer,
                                    rtx::scene::ModelCatalog{{.assets = "missing-folder",
                                                              .samples = RTX_TEST_DATA_DIR,
                                                              .sampleNames = {"cube", "lucy"},
                                                              .extensions = {"obj"}}},
                                    [](const rtx::scene::MeshSource&) {}};
    mcp::SceneTools tools{operations, []() -> std::expected<mcp::ToolResult, rtx::core::Error> {
                              return mcp::ToolResult{.text = "camera", .png = "png"};
                          }};
    std::unique_ptr<FakeAgent> owned{std::make_unique<FakeAgent>()};
    FakeAgent* agent{owned.get()};
    std::vector<Reply> replies;
    ClaudeChat chat{operations, tools, std::move(owned),
                    [this](Reply r) { replies.push_back(std::move(r)); }};

    Fixture() { (void)editor.addMesh("lucy", makeTriangle(), kSource); }

    void send(std::string_view message) {
        REQUIRE_FALSE(chat.refusal(message));
        chat.run(message, "haiku");
        chat.update();
        agent->events.emplace_back(Agent::Started{.model = "claude-haiku"});
        chat.update();
    }
    void answer(std::string text) {
        agent->events.emplace_back(Agent::Answered{.text = std::move(text)});
        chat.update();
    }
    // Calls a tool the way Claude Code does.
    std::string call(std::string_view tool, std::string_view arguments) {
        const auto& question = agent->questions.back();
        auto response = std::async(std::launch::async, [&] {
            return rtx::core::sendHttp(
                {.port = question.port,
                 .path = "/mcp",
                 .key = question.key,
                 .body = std::format(
                     R"({{"id":1,"method":"tools/call","params":{{"name":"{}","arguments":{}}}}})",
                     tool, arguments)},
                {.deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20},
                 .stop = {}});
        });
        while (response.wait_for(std::chrono::milliseconds{5}) != std::future_status::ready) {
            chat.update();
            operations.update();
            tools.update();
        }
        const auto result = response.get();
        REQUIRE(result);
        return result->body;
    }
    [[nodiscard]] float height() const { return scene.instances()[0].transform.position.y; }
};

constexpr std::string_view kUp = R"({"instance":"lucy","x":0,"y":0.5,"z":0})";

}  // namespace

TEST_CASE("Claude changes the scene and answers", "[claude-chat]") {
    Fixture f;
    f.send("Підніми Люсі двічі");
    REQUIRE(f.agent->questions.size() == 1);
    const auto& question = f.agent->questions[0];
    CHECK(question.begins);
    CHECK(question.model == "haiku");
    CHECK(question.text.contains(R"("name":"lucy_1")"));
    CHECK(question.text.ends_with("Підніми Люсі двічі"));
    CHECK(f.chat.state() == State::Thinking);
    CHECK(f.chat.refusal("ще"));

    CHECK(f.call("list_scene", "{}").contains("lucy_1"));
    CHECK(f.call("move", kUp).contains(R"(\"position\":[0,0.5,0])"));
    CHECK(f.call("take_snapshot", "{}").contains("image/png"));
    f.call("move", kUp);
    CHECK(f.height() == 1.0F);
    f.answer("Люсі тепер вища.");
    CHECK_FALSE(f.chat.busy());
    REQUIRE(f.replies.size() == 4);
    const std::string shown = plainText(f.replies[0]);
    INFO(shown);
    CHECK(shown.starts_with("/move lucy_1 0 0.5 0"));
    CHECK(plainText(f.replies[2]).contains("/list, a snapshot"));
    CHECK(plainText(f.replies[3]) == "Люсі тепер вища.");
    CHECK(f.replies[0].detail);
    CHECK(f.replies[0].turn == f.replies[3].turn);
    CHECK_FALSE(f.replies[3].detail);
    REQUIRE(f.replies[3].changes);
    CHECK(f.replies[3].changes->count == 2);
    CHECK(f.replies[3].changes->mark == f.operations.newestChange());

    // One step for undo.
    f.operations.submit(ops::Undo{}, [](const auto&) {});
    f.operations.update();
    CHECK(f.height() == 0.0F);
}

TEST_CASE("The conversation goes on and Claude hears of other changes", "[claude-chat]") {
    Fixture f;
    f.send("раз");
    f.call("move", kUp);
    f.answer("Є.");
    f.send("два");
    CHECK_FALSE(f.agent->questions[1].begins);
    CHECK(f.agent->questions[1].conversation == f.agent->questions[0].conversation);
    CHECK(f.agent->questions[1].text == "два");  // it knows the scene
    f.answer("Є.");
    f.operations.submit(ops::Undo{}, [](const auto&) {});
    f.operations.update();
    f.send("три");
    CHECK(f.agent->questions[2].text.contains("<scene>"));
    f.answer("Є.");

    f.chat.newConversation();
    f.send("чотири");
    CHECK(f.agent->questions[3].begins);
    CHECK(f.agent->questions[3].conversation != f.agent->questions[0].conversation);
}

TEST_CASE("A failed operation is told to Claude and shown", "[claude-chat]") {
    Fixture f;
    f.send("підніми коня");
    CHECK(
        f.call("move", R"({"instance":"horse","x":0,"y":1,"z":0})").contains(R"("isError":true)"));
    f.answer("Коня немає.");
    REQUIRE(f.replies.size() == 2);
    CHECK(f.replies[0].error);
    CHECK_FALSE(f.replies[1].error);
}

TEST_CASE("A list is shown shortened and is part of the message", "[claude-chat][list]") {
    Fixture f;
    f.send("постав багато");
    f.call("move", kUp);
    std::string entries = R"(["describe_object","lucy_1"])";
    for (int i = 0; i < 50; ++i) {
        entries += R"(,["add_object","lucy"],["set_position","lucy",0,1,0])";
    }
    CHECK(f.call("run_list", R"({"entries":[)" + entries + "]}").contains("lucy_2 to lucy_51"));
    CHECK(f.call("run_list", R"({"entries":[["add_object","lucy"],["move","horse",0,1,0]]})")
              .contains("Entry 2 (move)"));
    f.answer("Є.");
    REQUIRE(f.replies.size() == 5);
    const std::string shown = plainText(f.replies[1]);
    INFO(shown);
    CHECK(
        shown.starts_with("List: 100 changes, 1 question\n/add instance lucy\n/position lucy_2 "));
    CHECK(shown.ends_with("and 92 more"));
    CHECK(f.replies[2].error);
    CHECK(plainText(f.replies[2]).ends_with("Nothing of the list was done."));
    CHECK(plainText(f.replies[3]) == "Looked at: /info lucy_1");
    CHECK(f.scene.instances().size() == 51);

    std::string undone;
    f.operations.submit(ops::Undo{}, [&](const auto& result) {
        undone = std::get<ops::ChangeUndone>(*result).what;
    });
    f.operations.update();
    CHECK(f.scene.instances().size() == 1);
    CHECK(f.height() == 0.0F);
    CHECK(undone.contains("list of 100 changes: "));
    CHECK(undone.size() < 300);
}

TEST_CASE("Claude is selected at the start", "[claude-chat]") {
    CHECK(Responder{}.claude);
    Fixture f;
    f.chat.update();
    CHECK(f.agent->questions.empty());  // nothing before the first message
}

TEST_CASE("Stop keeps what was done and refuses the rest", "[claude-chat]") {
    Fixture f;
    f.send("раз");
    f.call("move", kUp);
    f.chat.stop();
    CHECK(f.agent->cancelled == 1);
    CHECK_FALSE(f.chat.busy());
    CHECK(plainText(f.replies.back()).contains("/undo"));
    CHECK(f.call("move", kUp).contains("stopped"));
    CHECK(f.height() == 0.5F);

    f.send("два");
    CHECK_FALSE(f.agent->questions[1].begins);
    CHECK(f.agent->questions[1].text.contains("<scene>"));
    f.chat.stop();
    CHECK(plainText(f.replies.back()) == "Stopped. Nothing was changed.");
}

TEST_CASE("A lost conversation begins again with the same message", "[claude-chat]") {
    Fixture f;
    f.send("раз");
    f.answer("Є.");
    f.chat.run("два", "haiku");
    f.chat.update();
    f.agent->events.emplace_back(
        Agent::Failed{.problem = Agent::Problem::UnknownConversation, .message = "unknown"});
    f.chat.update();
    REQUIRE(f.agent->questions.size() == 3);
    CHECK(f.agent->questions[2].begins);
    CHECK(f.agent->questions[2].text.ends_with("два"));
    CHECK(f.chat.busy());
    // It cannot go on for ever.
    f.agent->events.emplace_back(
        Agent::Failed{.problem = Agent::Problem::UnknownConversation, .message = "unknown"});
    f.chat.update();
    CHECK_FALSE(f.chat.busy());
    CHECK(f.replies.back().error);
}

TEST_CASE("Problems of Claude are shown and the next message starts afresh", "[claude-chat]") {
    Fixture f;
    f.chat.run("раз", "haiku");
    f.chat.update();
    f.agent->events.emplace_back(
        Agent::Failed{.problem = Agent::Problem::NotInstalled, .message = "Not found."});
    f.chat.update();
    CHECK(plainText(f.replies.back()) == "Not found. Nothing was changed.");
    const std::string first = f.agent->questions[0].conversation;
    f.send("два");
    CHECK(f.agent->questions[1].begins);
    CHECK(f.agent->questions[1].conversation != first);
}
