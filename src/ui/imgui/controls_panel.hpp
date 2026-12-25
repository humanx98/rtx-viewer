#pragma once

#include "ui/main_window.hpp"

namespace rtx::ui {

// Everything that can be clicked instead of asked for.
class ControlsPanel {
public:
    // Into the present window; scrolls when it does not fit.
    void draw(const UiState& state, const AssistantParts& parts, MessageLog& messages,
              UiActions& actions);

private:
    bool voiceOpen_{false};
};

}  // namespace rtx::ui
