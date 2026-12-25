#include "core/local_http.hpp"
#include "core/local_socket.hpp"
#include "core/png.hpp"
#include "fake_mirror.hpp"
#include "fake_viewer.hpp"
#include "mcp/external_access.hpp"
#include "mcp/scene_tools.hpp"
#include "mcp/server.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

using namespace rtx::mcp;
namespace json = rtx::core::json;
namespace ops = rtx::operations;
using rtx::core::HttpCall;
using rtx::core::HttpResponse;

namespace {

constexpr std::uint16_t kPort = 5000;

HttpCall goodCall() {
    return {.method = "POST",
            .path = "/mcp",
            .host = "127.0.0.1:5000",
            .origin = {},
            .key = "secret",
            .body = {}};
}

int refusal(const HttpCall& call, std::string_view key = "secret") {
    const auto response = refuse(call, kPort, key);
    return response ? response->status : 0;
}

ServerInfo info() {
    return {.instructions = "read me", .tools = sceneTools()};
}

HttpResponse answerTo(std::string_view body) {
    auto handled = handleMessage(info(), body);
    REQUIRE(std::holds_alternative<HttpResponse>(handled));
    return std::get<HttpResponse>(std::move(handled));
}

ToolCall toolCall(std::string name, std::string_view arguments = "{}") {
    auto parsed = json::parse(arguments);
    REQUIRE(parsed);
    return {.name = std::move(name), .arguments = std::move(*parsed)};
}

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
    int snapshots{0};
    SceneTools tools{operations, [this]() -> std::expected<ToolResult, rtx::core::Error> {
                         ++snapshots;
                         return ToolResult{.text = "camera", .png = "png"};
                     }};
    rtx::scene::UndoGroup group{editor.newGroup()};
    Access access{Access::Change};

    Fixture() { (void)editor.addMesh("lucy", makeTriangle(), kSource); }

    ToolResult run(std::string name, std::string_view arguments = "{}") {
        const auto call = std::make_shared<Call>(toolCall(std::move(name), arguments));
        int done = 0;
        tools.run(call, group, access, [&](const Finished&) { ++done; });
        operations.update();
        tools.update();
        CHECK(done == 1);
        return call->wait({}, std::chrono::milliseconds{0});
    }
};

}  // namespace

TEST_CASE("Only the holder of the key on this computer is served", "[mcp]") {
    CHECK(refusal(goodCall()) == 0);
    auto call = goodCall();
    call.host = "localhost:5000";
    CHECK(refusal(call) == 0);

    call = goodCall();
    call.path = "/";
    CHECK(refusal(call) == 404);
    call = goodCall();
    call.origin = "https://example.com";
    CHECK(refusal(call) == 403);
    call.origin = "null";
    CHECK(refusal(call) == 403);
    call = goodCall();
    for (const char* host : {"", "example.com:5000", "127.0.0.1", "127.0.0.1:5001"}) {
        call.host = host;
        CHECK(refusal(call) == 403);
    }
    call = goodCall();
    for (const char* key : {"", "secreT", "secret1", "secre"}) {
        call.key = key;
        CHECK(refusal(call) == 401);
    }
    CHECK(refusal(call, "") == 401);  // a server without a key serves nobody
    call.key = "";
    CHECK(refusal(call, "") == 401);
    call = goodCall();
    call.method = "GET";
    CHECK(refusal(call) == 405);
}

TEST_CASE("The protocol of MCP", "[mcp]") {
    CHECK(answerTo("nonsense").status == 400);
    CHECK(answerTo("[]").status == 400);
    CHECK(answerTo(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").status == 202);

    const auto hello =
        answerTo(R"({"id":"a","method":"initialize","params":{"protocolVersion":"2025-06-18"}})");
    CHECK(hello.status == 200);
    CHECK(hello.body.contains(R"("id":"a")"));
    CHECK(hello.body.contains(R"("protocolVersion":"2025-06-18")"));
    CHECK(hello.body.contains(R"("instructions":"read me")"));
    CHECK(answerTo(R"({"id":1,"method":"initialize","params":{"protocolVersion":"1999-01-01"}})")
              .body.contains(R"("protocolVersion":"2025-11-25")"));
    CHECK(answerTo(R"({"id":1,"method":"ping"})").body.contains(R"("result":{})"));
    CHECK(answerTo(R"({"id":1,"method":"server/discover"})").body.contains("-32601"));
    CHECK(answerTo(R"({"id":1,"method":"tools/call","params":{"name":"read_file"}})")
              .body.contains("-32602"));

    const auto list = json::parse(answerTo(R"({"id":1,"method":"tools/list"})").body);
    REQUIRE(list);
    const auto* tools = list->find("result")->find("tools")->array();
    REQUIRE(tools != nullptr);
    CHECK(tools->size() == sceneTools().size());
    for (const json::Value& tool : *tools) {
        INFO(*tool.find("name")->string());
        REQUIRE(tool.find("inputSchema")->find("type") != nullptr);
        CHECK(*tool.find("inputSchema")->find("type")->string() == "object");
    }

    const auto call =
        handleMessage(info(), R"({"id":7,"method":"tools/call","params":{"name":"undo"}})");
    REQUIRE(std::holds_alternative<CallRequest>(call));
    const auto& request = std::get<CallRequest>(call);
    CHECK(request.call.name == "undo");
    CHECK(formatResult(request.id, {.text = "t", .png = "foo", .error = false}).body ==
          R"({"jsonrpc":"2.0","id":7,"result":{"content":[{"type":"image","data":"Zm9v",)"
          R"("mimeType":"image/png"},{"type":"text","text":"t"}],"isError":false}})");
}

TEST_CASE("Every tool becomes an operation", "[mcp]") {
    const std::string vector = R"({"instance":"a","x":1,"y":2.5,"z":-3})";
    for (const ToolInfo& tool : sceneTools()) {
        if (tool.name == kSnapshotTool || tool.name == kListTool) {
            continue;
        }
        const std::string all =
            R"({"instance":"a","object":"a","mesh":"m","model":"m","name":"n","x":1,"y":2,"z":3,)"
            R"("rows":[1,0,0,4,0,1,0,5,0,0,1,6],"visible":true,"setting":"vsync","value":"on",)"
            R"("side":"top","direction":"closer"})";
        INFO(tool.name);
        CHECK(parseCall(toolCall(std::string{tool.name}, all)));
    }
    const auto move = parseCall(toolCall("move", vector));
    REQUIRE(move);
    CHECK(std::get<ops::ChangePosition>(*move).mode == ops::ChangeMode::Change);
    CHECK(std::get<ops::ChangePosition>(*move).value == glm::vec3{1.0F, 2.5F, -3.0F});
    const auto matrix =
        parseCall(toolCall("set_matrix", R"({"instance":"a","rows":[1,0,0,4,0,1,0,5,0,0,1,6]})"));
    REQUIRE(matrix);
    CHECK(std::get<ops::SetMatrix>(*matrix).matrix[3] == glm::vec4{4.0F, 5.0F, 6.0F, 1.0F});

    const auto closer = parseCall(toolCall("change_distance", R"({"direction":"farther"})"));
    REQUIRE(closer);
    CHECK_FALSE(std::get<ops::ChangeDistance>(*closer).closer);
    CHECK(std::get<ops::ChangeDistance>(*closer).factor == 1.5F);
    CHECK_FALSE(parseCall(toolCall("view_from", R"({"side":"corner"})")));
    CHECK_FALSE(parseCall(toolCall("set_visible", R"({"instance":"a","visible":"yes"})")));
    CHECK_FALSE(parseCall(toolCall("change_setting", R"({"setting":"model","value":"x"})")));
    CHECK_FALSE(parseCall(toolCall("read_file")));
    CHECK_FALSE(parseCall(toolCall("move", R"({"instance":"a","x":1,"y":2})")));
    CHECK_FALSE(parseCall(toolCall("move", R"({"instance":"a","x":"1","y":2,"z":3})")));
    CHECK_FALSE(parseCall(toolCall("describe_object")));
    CHECK_FALSE(parseCall(toolCall("set_matrix", R"({"instance":"a","rows":[1,2]})")));
}

TEST_CASE("Tools change the scene and answer with numbers", "[mcp]") {
    Fixture f;
    const auto moved = f.run("move", R"({"instance":"lucy","x":0.3,"y":0,"z":0})");
    CHECK_FALSE(moved.error);
    CHECK(moved.text.contains(R"("position":[0.3,0,0])"));
    CHECK(moved.text.contains(R"("box":{"min":)"));
    CHECK(f.run("list_scene").text.contains(R"("mesh":"lucy")"));
    CHECK(f.run("describe_object", R"({"object":"lucy_1"})").text.contains("matrix_rows"));
    CHECK(f.run("list_models").text.contains(R"("cube")"));

    const auto unknown = f.run("move", R"({"instance":"horse","x":1,"y":0,"z":0})");
    CHECK(unknown.error);
    CHECK(unknown.text.contains("horse"));
    CHECK(f.run("move", R"({"instance":"lucy"})").error);

    const auto snapshot = f.run("take_snapshot");
    CHECK(snapshot.png == "png");
    CHECK(f.snapshots == 1);
}

TEST_CASE("Calls of one message are one step for undo", "[mcp][undo]") {
    Fixture f;
    f.run("move", R"({"instance":"lucy","x":1,"y":0,"z":0})");
    f.run("list_scene");
    f.run("move", R"({"instance":"lucy","x":1,"y":0,"z":0})");
    REQUIRE(f.scene.instances()[0].transform.position.x == 2.0F);
    const auto undone = f.run("undo");
    CHECK(undone.text.contains(R"("changes":2)"));
    CHECK(f.scene.instances()[0].transform.position.x == 0.0F);
}

TEST_CASE("Tools for camera, settings and visibility", "[mcp]") {
    Fixture f;
    CHECK(f.run("set_visible", R"({"instance":"lucy","visible":false})")
              .text.contains(R"("visible":false)"));
    CHECK(f.run("list_scene").text.contains(R"("hidden":true)"));
    CHECK(f.run("get_settings").text.contains(R"("setting":"shared-buffer")"));
    CHECK(f.run("change_setting", R"({"setting":"shared-buffer","value":"off"})")
              .text.contains("also_different_now"));
    CHECK(f.run("change_setting", R"({"setting":"gpu","value":"integrated"})").error);
    CHECK(f.run("view_from", R"({"side":"front"})").text.contains(R"("angle_around":0)"));
    CHECK(f.run("get_camera").text.contains(R"("angle_up":0)"));
    CHECK(f.run("save_snapshot", R"({"name":"..\\..\\x"})").error);
    CHECK(f.run("clear_scene").text.contains(R"("deleted_meshes":1)"));
    CHECK(f.scene.empty());
}

TEST_CASE("A long scene is answered in parts and without paths", "[mcp]") {
    Fixture f;
    for (int i = 0; i < 149; ++i) {
        REQUIRE(f.editor.addInstance(f.scene.meshes()[0].id, std::nullopt));
    }
    const auto first = f.run("list_scene").text;
    CHECK(first.size() < 50'000);  // longer texts are cut by Claude Code
    CHECK(first.contains(R"("more_instances":50)"));
    CHECK_FALSE(first.contains(".obj"));
    const auto rest = f.run("list_scene", R"({"skip":100})").text;
    CHECK(rest.contains("lucy_150"));
    CHECK_FALSE(rest.contains("more_instances"));
    CHECK_FALSE(f.run("list_scene", R"({"skip":-5})").error);
}

TEST_CASE("A call that nobody waits for is not carried out", "[mcp]") {
    Fixture f;
    const auto call =
        std::make_shared<Call>(toolCall("move", R"({"instance":"lucy","x":1,"y":0,"z":0})"));
    CHECK(call->wait({}, std::chrono::milliseconds{0}).error);
    f.tools.run(call, f.group, Access::Change,
                [](const Finished& finished) { CHECK(finished.steps.empty()); });
    f.operations.update();
    CHECK(f.scene.instances()[0].transform.position.x == 0.0F);
}

// --- Lists (specs/014-operation-lists) ---

TEST_CASE("An entry of a list is a tool with its values in order", "[mcp][list]") {
    const auto entry = [](std::string_view text) { return parseEntry(*json::parse(text)); };
    const auto place = entry(R"(["set_position","a b",1,-2.5,3])");
    REQUIRE(place);
    const auto operation = parseCall(*place);
    REQUIRE(operation);
    CHECK(std::get<ops::ChangePosition>(*operation).instance == "a b");
    CHECK(std::get<ops::ChangePosition>(*operation).value == glm::vec3{1.0F, -2.5F, 3.0F});
    const auto matrix = entry(R"(["set_matrix","a",1,0,0,4,0,1,0,5,0,0,1,6])");
    REQUIRE(matrix);
    CHECK(parseCall(*matrix));
    CHECK(parseCall(*entry(R"(["add_object","cube"])")));
    CHECK(parseCall(*entry(R"(["get_camera"])")));
    CHECK_FALSE(parseCall(*entry(R"(["set_position","a",1,2])")));

    CHECK(entry(R"(["set_position","a",1,2,3,4])").error().contains("instance, x, y, z"));
    CHECK(entry(R"(["get_camera",1])").error().contains("no values"));
    CHECK(entry(R"(["fly","a"])").error().contains("fly"));
    for (const char* wrong : {R"(["take_snapshot"])", R"(["run_list",[["undo"]]])", "[]", "[1]",
                              R"("undo")", R"({"tool":"undo"})"}) {
        CHECK_FALSE(entry(wrong));
    }
}

TEST_CASE("A list is answered with every answer and a summary of the changes", "[mcp][list]") {
    Fixture f;
    const auto done = f.run("run_list", R"({"entries":[
        ["describe_object","lucy_1"],["add_object","lucy"],["set_position","lucy",1,2,3],
        ["add_object","lucy","Own"],["describe_object","lucy_2"],["add_object","lucy"],
        ["set_visible","lucy_1",true],["list_scene",3]]})");
    INFO(done.text);
    REQUIRE_FALSE(done.error);
    const auto answer = json::parse(done.text);
    REQUIRE(answer);
    CHECK(*answer->find("entries")->number() == 8);
    CHECK(json::format(*answer->find("done")) ==
          R"({"add_object":3,"set_position":1,"set_visible":1})");
    CHECK(json::format(*answer->find("names_chosen")) == R"({"lucy":["lucy_2 to lucy_3"]})");
    CHECK(json::format(*answer->find("notes")).contains("entry 7: nothing to change"));
    CHECK(answer->find("answers_left_out") == nullptr);
    const auto& answers = *answer->find("answers")->array();
    REQUIRE(answers.size() == 3);
    CHECK(*answers[0].find("entry")->number() == 1);
    CHECK(json::format(*answers[0].find("answer")).contains(R"("position":[0,0,0])"));
    CHECK(*answers[1].find("entry")->number() == 5);
    CHECK(json::format(*answers[1].find("answer")).contains(R"("position":[1,2,3])"));
    CHECK(answers[2].find("answer")->find("instances")->array()->size() == 1);  // skipped 3
}

TEST_CASE("A failed list names the entry and leaves nothing", "[mcp][list][undo]") {
    Fixture f;
    f.run("move", R"({"instance":"lucy","x":1,"y":0,"z":0})");  // the same message
    const auto steps = f.editor.undoSteps();
    const auto refused = [&](std::string_view entries) {
        const auto result = f.run("run_list", entries);
        CHECK(result.error);
        CHECK(result.text.contains("othing"));  // "Nothing of the list was done."
        CHECK(f.scene.instances().size() == 1);
        CHECK(f.scene.instances()[0].transform.position.x == 1.0F);
        CHECK(f.editor.undoSteps() == steps);
        CHECK(f.mirror.matches(f.scene));
        return result.text;
    };
    CHECK(refused(R"({"entries":[["move","horse",1,0,0],["add_object","lucy"]]})")
              .starts_with("Entry 1 (move) failed: "));
    CHECK(refused(R"({"entries":[["add_object","lucy"],["move","horse",1,0,0],["get_camera"]]})")
              .starts_with("Entry 2 (move) failed: "));
    CHECK(refused(R"({"entries":[["move","lucy",1,0,0],["add_object","lucy"],["fly"]]})")
              .starts_with("Entry 3 failed: "));
    CHECK(refused(R"({"entries":[["move","lucy",1,0,0],["undo"]]})")
              .starts_with("Entry 2 (undo) failed: "));
    CHECK(refused(R"({"entries":[["change_setting","backend","hiprt"]]})").contains("backend"));
    (void)refused(R"({"entries":[]})");
    (void)refused("{}");
}

TEST_CASE("Without the permission only questions are answered", "[mcp][list]") {
    Fixture f;
    f.access = Access::Read;
    CHECK_FALSE(f.run("list_scene").error);
    CHECK_FALSE(f.run("take_snapshot").error);
    CHECK_FALSE(f.run("run_list", R"({"entries":[["list_scene"],["get_settings"]]})").error);
    for (const auto& [tool, arguments] : std::vector<std::pair<std::string, std::string>>{
             {"move", R"({"instance":"lucy","x":1,"y":0,"z":0})"},
             {"undo", "{}"},
             {"save_snapshot", "{}"},
             {"reset_camera", "{}"},
             {"change_setting", R"({"setting":"vsync","value":"off"})"},
             {"run_list", R"({"entries":[["get_camera"],["move","lucy",1,0,0]]})"}}) {
        INFO(tool);
        const auto result = f.run(tool, arguments);
        CHECK(result.error);
        CHECK(result.text.contains("May change this scene"));
    }
    CHECK(f.scene.instances()[0].transform.position.x == 0.0F);
    CHECK(f.viewer.state.vsync);
}

TEST_CASE("Answers that are too long are left out and named", "[mcp][list]") {
    Fixture f;
    std::string entries = R"(["get_settings"])";
    for (int i = 1; i < 200; ++i) {
        entries += R"(,["get_settings"])";
    }
    const auto result = f.run("run_list", R"({"entries":[)" + entries + "]}");
    CHECK_FALSE(result.error);
    CHECK(result.text.size() < 55'000);
    const auto answer = json::parse(result.text);
    REQUIRE(answer);
    CHECK(answer->find("answers")->array()->size() +
              answer->find("answers_left_out")->array()->size() ==
          200);
}

TEST_CASE("The server answers over HTTP", "[mcp][http]") {
    auto server = Server::start(0, "secret", info(), std::chrono::milliseconds{5000});
    REQUIRE(server);
    const std::uint16_t port = (*server)->port();
    REQUIRE(port != 0);
    CHECK_FALSE(Server::start(port, "other", info()));  // the port is taken

    const auto send = [&](std::string_view key, std::string body) {
        const auto response = rtx::core::sendHttp(
            {.port = port, .path = "/mcp", .key = std::string{key}, .body = std::move(body)},
            {.deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10}, .stop = {}});
        REQUIRE(response);
        return *response;
    };
    CHECK(send("wrong", "{}").status == 401);
    CHECK(send("secret", R"({"id":1,"method":"ping"})").status == 200);

    HttpResponse response;
    {
        std::jthread client([&] {
            response = send("secret", R"({"id":1,"method":"tools/call","params":{"name":"undo"}})");
        });
        std::shared_ptr<Call> call;
        for (int i = 0; i < 500 && !call; ++i) {
            call = (*server)->takeCall();
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        }
        REQUIRE(call);
        CHECK(call->tool().name == "undo");
        CHECK(call->begin());
        call->answer({.text = "готово", .png = {}});
    }
    CHECK(response.body.contains("готово"));

    // Ending the server does not wait for a call that nobody carries out.
    const auto start = std::chrono::steady_clock::now();
    std::jthread client([&] {
        (void)send("secret", R"({"id":1,"method":"tools/call","params":{"name":"undo"}})");
    });
    std::shared_ptr<Call> waiting;
    for (int i = 0; i < 500 && !waiting; ++i) {
        waiting = (*server)->takeCall();
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    CHECK(waiting);
    server->reset();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{4});
}

TEST_CASE("Other sessions get the same key every time", "[mcp][http]") {
    Fixture f;
    const auto folder = std::filesystem::temp_directory_path() / "rtx-viewer-mcp-test";
    std::filesystem::remove_all(folder);
    const auto port = rtx::core::LocalSocket::freePort();
    REQUIRE(port);
    const ExternalAccess::Config config{.port = *port, .keyFile = folder / "mcp_key"};
    std::string command;
    {
        ExternalAccess access(f.operations, f.tools, config, [](const Finished&) {});
        CHECK_FALSE(access.enabled());
        CHECK_FALSE(std::filesystem::exists(config.keyFile));  // nothing before it is wanted
        access.setEnabled(true);
        REQUIRE(access.enabled());
        command = access.command();
        CHECK(command.contains(std::format("http://127.0.0.1:{}/mcp", *port)));

        ExternalAccess second(f.operations, f.tools, config, [](const Finished&) {});
        second.setMayChange(true);
        CHECK_FALSE(second.mayChange());
        CHECK_FALSE(second.enabled());
        CHECK(second.problem().contains("RTX_VIEWER_MCP_PORT"));
    }
    ExternalAccess again(f.operations, f.tools, config, [](const Finished&) {});
    again.setEnabled(true);
    CHECK_FALSE(again.mayChange());
    again.setMayChange(true);
    CHECK(again.mayChange());
    again.setMayChange(false);
    CHECK(again.enabled());  // still for looking
    again.setMayChange(true);
    again.setEnabled(false);
    again.setEnabled(true);
    CHECK_FALSE(again.mayChange());  // the permission has to be given again
    CHECK(again.command() == command);
    again.setEnabled(false);
    CHECK_FALSE(again.enabled());
    std::filesystem::remove_all(folder);
}

TEST_CASE("A PNG file has its parts", "[png]") {
    const std::vector<std::uint8_t> grey(std::size_t{64} * 64 * 3, 128);
    const std::string file = rtx::core::encodePng(64, 64, grey);
    CHECK(file.starts_with("\x89PNG\r\n\x1A\n"));
    CHECK(file.substr(12, 4) == "IHDR");
    CHECK(file.size() < 400);  // compressed
    CHECK(file.ends_with("IEND\xAE\x42\x60\x82"));
    const std::array<std::uint8_t, 3> pixel{1, 2, 3};
    CHECK(rtx::core::encodePng(1, 1, pixel).size() > 60);
}
