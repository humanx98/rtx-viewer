#include "core/json.hpp"
#include "language/language_file.hpp"
#include "language/language_setup.hpp"
#include "language/llama_server/llama_server.hpp"
#include "language/llama_server/protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

using namespace rtx::language;
using rtx::core::ComputeDevice;
using Kind = llama_server::StartProblem::Kind;

namespace {

const ComputeDevice kGpu = rtx::core::makeComputeDevices(std::vector<rtx::core::GpuDescription>{
    {.name = "AMD Radeon RX 6800M", .discrete = true, .integrated = false}})[0];

std::optional<LanguageModel::Event> waitForEvent(LanguageModel& model) {
    for (int i = 0; i < 1000; ++i) {
        if (auto event = model.takeEvent(); event) {
            return event;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("Known language models are pinned and checked, others are found", "[language]") {
    const auto folder = std::filesystem::temp_directory_path() /
                        ("rtx-viewer-llm-" + std::to_string(std::random_device{}()));
    CHECK(listModels(folder).size() == listModels({}).size());  // no such folder
    std::filesystem::create_directories(folder);
    const auto known = listModels(folder);
    std::ofstream(folder / "my model.gguf") << "x";
    std::ofstream(folder / "notes.txt") << "x";
    std::ofstream(folder / known[0].fileName()) << "wrong size";
    const auto models = listModels(folder);
    REQUIRE(models.size() == known.size() + 1);
    CHECK_FALSE(models[0].installed);
    CHECK(models.back().name == "my model");
    CHECK(models.back().installed);
    CHECK_FALSE(models.back().downloadable);
    CHECK(defaultModel(known) == 0);
    CHECK(defaultModel(models) == models.size() - 1);
    std::filesystem::remove_all(folder);

    for (const ModelFile& model : known) {
        const auto file = remoteFile(model, folder);
        CHECK(file.url.starts_with("https://huggingface.co/"));
        CHECK_FALSE(file.url.contains("/main/"));
        CHECK(file.sha256.size() == 64);
        CHECK(file.path == folder / model.fileName());
    }
    const auto server = serverArchive(folder);
    CHECK(server.url.starts_with("https://github.com/ggml-org/llama.cpp/releases/download/"));
    CHECK(server.sha256.size() == 64);
    CHECK(serverProgram(folder).parent_path() == serverFolder(folder));
}

// Hidden, because it needs the network (30 MB): rtx_unit_tests [download]
TEST_CASE("The server is downloaded, checked and unpacked", "[.][download]") {
    const auto folder = std::filesystem::temp_directory_path() /
                        ("rtx-viewer-llm-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(folder / "llm");
    std::ofstream(folder / "llm" / "any.gguf") << "x";
    LanguageSetup setup({.modelDirectory = folder / "llm",
                         .serverDirectory = folder / "llama.cpp",
                         .devices = {kGpu},
                         .device = 0,
                         .model = "any"});
    REQUIRE(setup.missing().size() == 1);
    CHECK_FALSE(setup.ready());
    setup.install();
    for (int i = 0; i < 6000 && setup.busy(); ++i) {
        setup.update();
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    INFO(setup.error());
    CHECK(setup.state() == LanguageSetup::State::Idle);
    CHECK(setup.ready());
    CHECK(setup.missing().empty());
    CHECK_FALSE(std::filesystem::exists(serverArchive(folder / "llama.cpp").path));
    const std::vector<std::string> arguments{"--version"};
    auto server = rtx::core::ChildProcess::start(setup.engine().server, arguments);
    REQUIRE(server);
    for (int i = 0; i < 1000 && !server->exitCode(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    CHECK(server->exitCode() == 0);
    std::filesystem::remove_all(folder);
}

TEST_CASE("The server listens on this machine only and wants the key", "[language]") {
    const auto gpu = llama_server::serverArguments("m.gguf", "Vulkan1", 1234, "k");
    const auto after = [](const std::vector<std::string>& arguments, std::string_view name) {
        const auto found = std::ranges::find(arguments, name);
        return found == arguments.end() ? std::string{} : *(found + 1);
    };
    CHECK(after(gpu, "--host") == "127.0.0.1");
    CHECK(after(gpu, "--port") == "1234");
    CHECK(after(gpu, "--api-key") == "k");
    CHECK(after(gpu, "--device") == "Vulkan1");
    CHECK(after(gpu, "--n-gpu-layers") == "all");
    const auto cpu = llama_server::serverArguments("m.gguf", "", 1, "k");
    CHECK(after(cpu, "--device") == "none");
    CHECK(after(cpu, "--n-gpu-layers") == "0");
}

TEST_CASE("The GPU is found in the list of the server", "[language]") {
    const std::string_view listing =
        "Available devices:\r\n"
        "  Vulkan0: AMD Radeon(TM) Graphics (24367 MiB, 23000 MiB free)\r\n"
        "  Vulkan1: AMD Radeon RX 6800M (12272 MiB, 11474 MiB free)\r\n";
    CHECK(llama_server::findDevice(listing, kGpu) == "Vulkan1");
    CHECK_FALSE(llama_server::findDevice("Available devices:\n", kGpu));
    CHECK_FALSE(llama_server::findDevice("", kGpu));
}

TEST_CASE("A question carries its turns and the schema", "[language]") {
    Question question;
    question.turns = {{.role = Turn::Role::System, .text = "Rules"},
                      {.role = Turn::Role::User, .text = "Привіт \"тобі\""}};
    question.schema = R"({"type":"object"})";
    const auto body = rtx::core::json::parse(llama_server::formatQuestion(question));
    REQUIRE(body);
    const auto& turns = *body->find("messages")->array();
    REQUIRE(turns.size() == 2);
    CHECK(*turns[0].find("role")->string() == "system");
    CHECK(*turns[1].find("content")->string() == "Привіт \"тобі\"");
    CHECK(body->find("response_format")->find("json_schema")->find("schema")->object() != nullptr);
    question.schema.clear();
    const auto free = rtx::core::json::parse(llama_server::formatQuestion(question));
    REQUIRE(free);
    CHECK(free->find("response_format") == nullptr);
}

TEST_CASE("Answers and refusals of the server", "[language]") {
    const auto answer = llama_server::parseAnswer(
        200, R"({"choices":[{"finish_reason":"stop","message":{"content":"{}"}}],)"
             R"("timings":{"prompt_n":12,"predicted_n":3}})");
    REQUIRE(answer);
    CHECK(answer->text == "{}");
    CHECK(answer->promptTokens == 12);
    CHECK(answer->answerTokens == 3);
    CHECK(llama_server::parseAnswer(
              200, R"({"choices":[{"finish_reason":"length","message":{"content":"{"}}]})")
              .error()
              .message.contains("cut off"));
    CHECK(llama_server::parseAnswer(400, R"({"error":{"message":"too many tokens"}})")
              .error()
              .message.contains("too many tokens"));
    CHECK_FALSE(llama_server::parseAnswer(500, "oops"));
    CHECK_FALSE(llama_server::parseAnswer(200, "[]"));
    CHECK_FALSE(llama_server::parseAnswer(200, R"({"choices":[]})"));
}

TEST_CASE("The output of the server explains why it ended", "[language]") {
    using llama_server::explainStart;
    CHECK(explainStart("srv: couldn't bind HTTP server socket, port: 1").kind == Kind::PortTaken);
    CHECK(explainStart("ggml_vulkan: Device memory allocation of size 5 failed.\n"
                       "vk::Device::allocateMemory: ErrorOutOfDeviceMemory\nfailed to load model")
              .kind == Kind::NoMemory);
    CHECK(explainStart("invalid magic characters\nerror loading model").kind == Kind::BadModel);
    CHECK(explainStart("").kind == Kind::Other);
}

TEST_CASE("A server that does not start is reported and can be asked again", "[language]") {
    const auto model = createLlamaServer({});
    // CMake ends at once, because it does not know the arguments.
    Question question;
    question.engine = {.server = RTX_TEST_CMAKE, .modelFile = "none.gguf", .device = {}};
    for (int i = 0; i < 2; ++i) {
        model->ask(question);
        CHECK(std::holds_alternative<LanguageModel::LoadStarted>(waitForEvent(*model).value()));
        CHECK(std::holds_alternative<LanguageModel::Failed>(waitForEvent(*model).value()));
        CHECK(std::holds_alternative<LanguageModel::Released>(waitForEvent(*model).value()));
    }
    question.engine.server = "no-such-program";
    model->ask(question);
    CHECK(std::holds_alternative<LanguageModel::LoadStarted>(waitForEvent(*model).value()));
    CHECK(std::holds_alternative<LanguageModel::Failed>(waitForEvent(*model).value()));
}
