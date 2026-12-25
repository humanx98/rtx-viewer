#pragma once

#include "ui/main_window.hpp"

#include <cstddef>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace rtx::ui {

// The conversation and the input field.
class ChatPanel {
public:
    // Into the present window. Returns whether the microphone button is held.
    [[nodiscard]] bool draw(const UiState& state, const AssistantParts& parts, UiActions& actions);

    // The recording has ended by itself or by the user: the text goes into the field.
    void focusInput() noexcept { focusInput_ = true; }

private:
    void drawHistory(const UiState& state, const AssistantParts& parts, UiActions& actions);
    void drawMessage(const assistant::Message& message, std::size_t index);
    void drawReply(const assistant::Reply& reply, std::size_t index, const UiState& state,
                   std::span<const assistant::ChatEntry> history, UiActions& actions);
    void drawReplyLine(const assistant::Reply& reply, std::size_t index, const UiState& state,
                       const std::vector<std::size_t>& details, UiActions& actions);
    void drawCopyButton(std::size_t index, const std::string& text);
    [[nodiscard]] bool drawInput(const AssistantParts& parts, float height, float lines);

    bool focusInput_{false};
    std::set<std::size_t> openDetails_;  // entries whose details are shown
    std::size_t copied_{0};              // the entry that was copied last
    double copiedUntil_{-1.0};           // how long this is shown

    // Rows that are out of sight are not drawn, only their height is kept.
    std::vector<float> rowHeights_;
    float rowWidth_{0.0F};
    std::size_t shownEntries_{0};
    float lastScrollMax_{0.0F};
    float statusHeight_{0.0F};
};

}  // namespace rtx::ui
