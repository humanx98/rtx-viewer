#pragma once

#include "assistant/assistant.hpp"
#include "assistant/claude_chat.hpp"
#include "assistant/responder.hpp"
#include "assistant/sentence_chat.hpp"
#include "language/language_setup.hpp"
#include "mcp/external_access.hpp"

namespace rtx::ui {

// Window title; the default dock layout of MainWindow refers to it.
inline constexpr const char* kAssistantTitle = "Assistant";

// What the panel shows and changes; nothing may be null.
struct AssistantParts {
    assistant::Assistant* assistant;
    assistant::Responder* responder;
    language::LanguageSetup* setup;
    assistant::SentenceChat* sentences;
    assistant::ClaudeChat* claude;
    mcp::ExternalAccess* external;
};

// The Assistant panel: chat history, input field, voice input and its settings
// (specs/008-assistant-panel/contracts/ui.md).
class AssistantPanel {
public:
    // Draws the panel and updates the assistant, once per frame.
    void draw(const AssistantParts& parts);

private:
    void drawInput(assistant::Assistant& assistant);
    // Returns whether the record button is held.
    [[nodiscard]] bool drawButtons(assistant::Assistant& assistant);

    float footerHeight_{200.0F};  // of the previous frame; the history gets the rest
    std::size_t shownMessages_{0};
    std::size_t shownText_{0};  // bytes of the answer that is being written
    bool focusInput_{false};
    bool wasHeld_{false};
    bool focusLost_{false};  // while the button was held
};

}  // namespace rtx::ui
