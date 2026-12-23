#pragma once

#include "assistant/assistant.hpp"
#include "assistant/sentence_chat.hpp"
#include "language/language_setup.hpp"

namespace rtx::ui {

// Window title; the default dock layout of MainWindow refers to it.
inline constexpr const char* kAssistantTitle = "Assistant";

// The Assistant panel: chat history, input field, voice input and its settings
// (specs/008-assistant-panel/contracts/ui.md).
class AssistantPanel {
public:
    // Draws the panel and updates `assistant`, once per frame.
    void draw(assistant::Assistant& assistant, language::LanguageSetup& setup,
              assistant::SentenceChat& sentences);

private:
    void drawInput(assistant::Assistant& assistant);
    // Returns whether the record button is held.
    [[nodiscard]] bool drawButtons(assistant::Assistant& assistant);

    float footerHeight_{200.0F};  // of the previous frame; the history gets the rest
    std::size_t shownMessages_{0};
    bool focusInput_{false};
    bool wasHeld_{false};
};

}  // namespace rtx::ui
