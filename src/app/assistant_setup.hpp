#pragma once

#include "assistant/assistant.hpp"
#include "language/language_model.hpp"
#include "language/language_setup.hpp"
#include "render/device_info.hpp"

#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace rtx::app {

// Builds the assistant with the real microphone and recogniser. `gpus` are the viewer's Vulkan
// devices. Reads the RTX_VIEWER_VOICE_* variables (specs/008-assistant-panel/contracts/ui.md).
[[nodiscard]] std::unique_ptr<assistant::Assistant>
createAssistant(std::span<const render::DeviceInfo> gpus);

// Which language model runs where. Reads RTX_VIEWER_LLM_MODEL and RTX_VIEWER_LLM_DEVICE
// (specs/011-language-model/contracts/ui.md).
[[nodiscard]] std::unique_ptr<language::LanguageSetup>
createLanguageSetup(std::span<const render::DeviceInfo> gpus);

// The language model in its own process. Reads RTX_VIEWER_LLM_IDLE_SECONDS.
[[nodiscard]] std::unique_ptr<language::LanguageModel> createLanguageModel();

// Debug aid: RTX_VIEWER_VOICE_TEST=<file>[;<file>...] recognises audio files one after the other as
// if they had been spoken and logs the results; RTX_VIEWER_VOICE_TEST_EXIT=1 then closes the
// window.
class VoiceTest {
public:
    VoiceTest();

    // Call once per frame when the viewer is idle. Returns true when the window should close.
    [[nodiscard]] bool update(assistant::Assistant& assistant, double now);

private:
    std::vector<std::filesystem::path> files_;
    std::size_t next_{0};
    double waitUntil_{0.0};
    bool started_{false};
    bool exit_{false};
};

}  // namespace rtx::app
