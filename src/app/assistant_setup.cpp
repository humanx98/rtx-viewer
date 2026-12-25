#include "app/assistant_setup.hpp"

#include "claude/claude_code.hpp"
#include "core/log.hpp"
#include "language/llama_server/llama_server.hpp"
#include "speech/miniaudio/microphone.hpp"
#include "speech/whisper/whisper_transcriber.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace rtx::app {

namespace {

// Quiet time before the first and between the test phrases, to see the undisturbed frame rate.
constexpr double kTestPause = 3.0;

[[nodiscard]] std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

[[nodiscard]] std::vector<core::ComputeDevice>
computeDevices(std::span<const render::DeviceInfo> gpus) {
    std::vector<core::GpuDescription> descriptions;
    descriptions.reserve(gpus.size());
    for (const render::DeviceInfo& gpu : gpus) {
        descriptions.push_back({.name = gpu.name,
                                .discrete = gpu.type == render::DeviceType::Discrete,
                                .integrated = gpu.type == render::DeviceType::Integrated});
    }
    return core::makeComputeDevices(descriptions);
}

[[nodiscard]] std::filesystem::path projectFolder() {
    return std::filesystem::path{RTX_PROJECT_DIR}.make_preferred();
}

// The device that a variable names, or the default one.
[[nodiscard]] std::size_t chosenDevice(const char* variable,
                                       std::span<const core::ComputeDevice> devices) {
    const std::string name = environment(variable);
    if (name.empty()) {
        return 0;
    }
    const auto index = core::findComputeDevice(devices, name);
    if (!index) {
        core::logWarn("{}: no device matches '{}'", variable, name);
    }
    return index.value_or(0);
}

}  // namespace

std::unique_ptr<assistant::Assistant> createAssistant(std::span<const render::DeviceInfo> gpus) {
    const auto project = projectFolder();
    assistant::AssistantConfig config{
        .modelDirectory = project / "models",
        .vocabularyFile = project / "config" / "voice_terms.txt",
        .devices = computeDevices(gpus),
        .device = 0,
        .language = speech::Language::Ukrainian,
        .model = environment("RTX_VIEWER_VOICE_MODEL"),
        .logTranscripts = !environment("RTX_VIEWER_VOICE_TEST").empty(),
    };
    if (const std::string terms = environment("RTX_VIEWER_VOICE_TERMS"); !terms.empty()) {
        config.vocabularyFile = terms;
    }
    config.device = chosenDevice("RTX_VIEWER_VOICE_DEVICE", config.devices);
    if (const std::string language = environment("RTX_VIEWER_VOICE_LANGUAGE"); language == "en") {
        config.language = speech::Language::English;
    } else if (language == "auto") {
        config.language = speech::Language::Auto;
    } else if (!language.empty() && language != "uk") {
        core::logWarn("RTX_VIEWER_VOICE_LANGUAGE: '{}' is not uk, en or auto", language);
    }
    return std::make_unique<assistant::Assistant>(std::move(config), speech::createMicrophone(),
                                                  speech::createWhisperTranscriber());
}

std::unique_ptr<language::LanguageSetup>
createLanguageSetup(std::span<const render::DeviceInfo> gpus) {
    const auto models = projectFolder() / "models";
    language::SetupConfig config{.modelDirectory = models / "llm",
                                 .serverDirectory = models / "llama.cpp",
                                 .devices = computeDevices(gpus),
                                 .device = 0,
                                 .model = environment("RTX_VIEWER_LLM_MODEL")};
    config.device = chosenDevice("RTX_VIEWER_LLM_DEVICE", config.devices);
    return std::make_unique<language::LanguageSetup>(std::move(config));
}

std::unique_ptr<language::LanguageModel> createLanguageModel() {
    language::LlamaServerTimes times;
    if (const std::string idle = environment("RTX_VIEWER_LLM_IDLE_SECONDS"); !idle.empty()) {
        int seconds = 0;
        const char* end = idle.data() + idle.size();
        if (std::from_chars(idle.data(), end, seconds).ptr == end && seconds > 0) {
            times.unused = std::chrono::seconds{seconds};
        } else {
            core::logWarn("RTX_VIEWER_LLM_IDLE_SECONDS: '{}' is not a number of seconds", idle);
        }
    }
    return language::createLlamaServer(times);
}

std::unique_ptr<claude::Agent> createClaude() {
    return claude::createClaudeCode({.program = environment("RTX_VIEWER_CLAUDE"),
                                     .workingDirectory = projectFolder() / ".cache" / "claude"});
}

assistant::Responder startResponder() {
    assistant::Responder responder;
    if (const std::string name = environment("RTX_VIEWER_ASSISTANT"); name == "local") {
        responder.claude = false;
    } else if (!name.empty() && name != "claude") {
        core::logWarn("RTX_VIEWER_ASSISTANT: '{}' is not local or claude", name);
    }
    if (const std::string model = environment("RTX_VIEWER_CLAUDE_MODEL"); !model.empty()) {
        auto& models = responder.claudeModels;
        const auto found = std::ranges::find(models, model);
        responder.claudeModel = static_cast<std::size_t>(found - models.begin());
        if (found == models.end()) {
            models.push_back(model);  // a full name
        }
    }
    return responder;
}

mcp::ExternalAccess::Config externalAccessConfig() {
    mcp::ExternalAccess::Config config{.keyFile = projectFolder() / ".cache" / "mcp_key"};
    if (const std::string text = environment("RTX_VIEWER_MCP_PORT"); !text.empty()) {
        std::uint16_t port = 0;
        const char* end = text.data() + text.size();
        if (std::from_chars(text.data(), end, port).ptr == end && port > 0) {
            config.port = port;
        } else {
            core::logWarn("RTX_VIEWER_MCP_PORT: '{}' is not a port", text);
        }
    }
    return config;
}

void allowExternalAccess(mcp::ExternalAccess& access) {
    if (const std::string wanted = environment("RTX_VIEWER_MCP"); wanted == "1") {
        access.setMayChange(true);
    } else if (wanted == "read") {
        access.setEnabled(true);
    }
}

VoiceTest::VoiceTest() : exit_(environment("RTX_VIEWER_VOICE_TEST_EXIT") == "1") {
    const std::string list = environment("RTX_VIEWER_VOICE_TEST");
    std::string_view rest = list;
    while (!rest.empty()) {
        const std::size_t end = rest.find(';');
        if (const std::string_view file = rest.substr(0, end); !file.empty()) {
            files_.emplace_back(file);
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
}

bool VoiceTest::update(assistant::Assistant& assistant, double now) {
    if (files_.empty() || assistant.busy()) {
        waitUntil_ = now + kTestPause;
        return false;
    }
    if (!started_) {
        started_ = true;
        waitUntil_ = now + kTestPause;
    }
    if (now < waitUntil_) {
        return false;
    }
    if (next_ == files_.size()) {
        return exit_;
    }
    const std::filesystem::path& file = files_[next_++];
    if (auto clip = speech::loadAudioFile(file); clip) {
        core::logInfo("voice: recognising {}", file.filename().string());
        assistant.submitClip(std::move(*clip));
    } else {
        core::logError("{}", clip.error().message);
    }
    return false;
}

}  // namespace rtx::app
