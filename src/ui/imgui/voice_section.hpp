#pragma once

#include "ui/main_window.hpp"

namespace rtx::ui {

// "Voice and Claude": who answers, Claude, speech, other sessions and the local model.
void drawVoiceSection(const AssistantParts& parts);

// Downloads that are needed or run, with their progress; nothing when there are none.
void drawSpeechDownload(assistant::Assistant& assistant);
void drawModelDownload(language::LanguageSetup& setup);

// "Claude Haiku" or the name of the local model.
[[nodiscard]] std::string answererName(const AssistantParts& parts);

}  // namespace rtx::ui
