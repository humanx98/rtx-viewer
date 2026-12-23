#include "app/assistant_setup.hpp"

#include "core/log.hpp"
#include "speech/miniaudio/microphone.hpp"
#include "speech/whisper/whisper_transcriber.hpp"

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

}  // namespace

std::unique_ptr<assistant::Assistant> createAssistant(std::span<const render::DeviceInfo> gpus) {
    std::vector<speech::GpuDescription> descriptions;
    descriptions.reserve(gpus.size());
    for (const render::DeviceInfo& gpu : gpus) {
        descriptions.push_back({.name = gpu.name,
                                .discrete = gpu.type == render::DeviceType::Discrete,
                                .integrated = gpu.type == render::DeviceType::Integrated});
    }
    const auto project = std::filesystem::path{RTX_PROJECT_DIR}.make_preferred();
    assistant::AssistantConfig config{
        .modelDirectory = project / "models",
        .vocabularyFile = project / "config" / "voice_terms.txt",
        .devices = speech::makeSpeechDevices(descriptions),
        .device = 0,
        .language = speech::Language::Ukrainian,
        .model = environment("RTX_VIEWER_VOICE_MODEL"),
        .logTranscripts = !environment("RTX_VIEWER_VOICE_TEST").empty(),
    };
    if (const std::string terms = environment("RTX_VIEWER_VOICE_TERMS"); !terms.empty()) {
        config.vocabularyFile = terms;
    }
    if (const std::string device = environment("RTX_VIEWER_VOICE_DEVICE"); !device.empty()) {
        if (const auto index = speech::findSpeechDevice(config.devices, device); index) {
            config.device = *index;
        } else {
            core::logWarn("RTX_VIEWER_VOICE_DEVICE: no device matches '{}'", device);
        }
    }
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
