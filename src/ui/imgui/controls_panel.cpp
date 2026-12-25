#include "ui/imgui/controls_panel.hpp"

#include "ui/imgui/theme.hpp"
#include "ui/imgui/voice_section.hpp"
#include "ui/imgui/widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>

namespace rtx::ui {

namespace {

using operations::Setting;
using operations::SettingChoice;
using operations::SettingInfo;

[[nodiscard]] const SettingInfo* find(const std::vector<SettingInfo>& settings, Setting wanted) {
    const auto found = std::ranges::find(settings, wanted, &SettingInfo::setting);
    return found == settings.end() ? nullptr : &*found;
}

// The choice that a click on a switch asks for.
[[nodiscard]] const SettingChoice* other(const SettingInfo& info) {
    const auto found = std::ranges::find_if(
        info.choices, [&](const SettingChoice& choice) { return choice.value != info.value; });
    return found == info.choices.end() ? nullptr : &*found;
}

void drawScene(const UiState& state, const std::string& busy, UiActions& actions) {
    sectionTitle("Scene");
    const bool empty = state.meshCount == 0;
    std::string_view undoHint = "Takes the last change back: scene, camera or setting.";
    std::string_view clearHint = "Deletes all objects. Undo brings them back.";
    if (!busy.empty()) {
        undoHint = clearHint = busy;
    } else {
        if (state.newestChange == 0) {
            undoHint = "There is nothing to take back.";
        }
        if (empty) {
            clearHint = "The scene is empty.";
        }
    }
    const std::array buttons{
        RowButton{.label = "Open OBJ",
                  .options = {.enabled = busy.empty(), .hint = busy.empty() ? "Ctrl+O" : busy}},
        RowButton{
            .label = "Undo",
            .options = {.enabled = busy.empty() && state.newestChange != 0, .hint = undoHint}},
        RowButton{.label = "Clear",
                  .options = {.enabled = busy.empty() && !empty, .hint = clearHint}},
    };
    if (const auto clicked = buttonRow(buttons); clicked == 0U) {
        actions.openRequested = true;
    } else if (clicked == 1U) {
        actions.operation = operations::Undo{};
    } else if (clicked == 2U) {
        actions.operation = operations::ClearScene{};
    }
    text(std::format("{} mesh{}, {} instance{}", state.meshCount, state.meshCount == 1 ? "" : "es",
                     state.instanceCount, state.instanceCount == 1 ? "" : "s"),
         Tone::Secondary, TextSize::Small);
}

void drawCamera(const std::string& busy, UiActions& actions) {
    sectionTitle("Camera");
    const Options options{.enabled = busy.empty(), .hint = busy};
    const std::array buttons{
        RowButton{.label = "Front", .options = options},
        RowButton{.label = "Side", .options = options},
        RowButton{.label = "Top", .options = options},
        RowButton{.label = "Reset", .options = options},
    };
    const auto clicked = buttonRow(buttons);
    if (!clicked) {
        return;
    }
    switch (*clicked) {
    case 0:
        actions.operation = operations::ViewFrom{.view = scene::FixedView::Front};
        break;
    case 1:
        actions.operation = operations::ViewFrom{.view = scene::FixedView::Right};
        break;
    case 2:
        actions.operation = operations::ViewFrom{.view = scene::FixedView::Top};
        break;
    default:
        actions.operation = operations::ResetCamera{};
        break;
    }
}

void drawPicture(const SettingInfo& pause, const std::string& busy, UiActions& actions) {
    const bool paused = pause.value == "on";
    const SettingChoice* change = other(pause);
    const bool possible = change != nullptr && change->reason.empty();
    std::string pauseHint = paused ? "Continues rendering."
                                   : "Stops rendering; the last picture stays. Mouse and keys do "
                                     "not move the camera while paused.";
    if (!possible && change != nullptr) {
        pauseHint = "Not possible: " + change->reason;
    }
    const std::array buttons{
        RowButton{.label = paused ? "Resume##pause" : "Pause##pause",
                  .options = {.enabled = possible, .hint = pauseHint}},
        RowButton{.label = "Snapshot",
                  .options = {.enabled = busy.empty() && possible,
                              .hint = busy.empty()
                                          ? "Saves the picture without the panel as PNG in "
                                            "the folder snapshots."
                                          : busy}},
    };
    const auto clicked = buttonRow(buttons);
    if (clicked == 0U) {
        actions.setting = change->apply;
    } else if (clicked == 1U) {
        actions.operation = operations::SaveSnapshot{};
    }
}

void drawList(const SettingInfo& info, const char* label, const std::string& busy,
              UiActions& actions) {
    std::vector<Choice> choices;
    std::optional<std::size_t> selected;
    for (const SettingChoice& choice : info.choices) {
        if (choice.value == info.value) {
            selected = choices.size();
        }
        choices.push_back({.text = choice.title, .reason = choice.reason});
    }
    const auto chosen =
        choiceList(label, choices, selected, {.enabled = busy.empty(), .hint = busy});
    if (chosen) {
        actions.setting = info.choices[*chosen].apply;
    }
}

// Why a switch cannot be used, or what it does.
[[nodiscard]] std::string switchHint(const SettingInfo& info, const SettingChoice* change,
                                     const std::string& busy, std::string_view what) {
    if (!busy.empty()) {
        return busy;
    }
    if (change != nullptr && !change->reason.empty()) {
        return "Not available: " + change->reason;
    }
    return info.reason.empty() ? std::string{what} : std::format("{} ({})", what, info.reason);
}

void drawSwitch(const SettingInfo& info, const char* label, const std::string& busy,
                std::string_view what, UiActions& actions) {
    const SettingChoice* change = other(info);
    const std::string explanation = switchHint(info, change, busy, what);
    const bool enabled = busy.empty() && change != nullptr && change->reason.empty();
    if (toggle(label, info.value == "on", {.enabled = enabled, .hint = explanation})) {
        actions.setting = change->apply;
    }
}

void drawFramesInFlight(const SettingInfo& info, const std::string& busy, UiActions& actions) {
    const SettingChoice* change = other(info);
    const std::string explanation = switchHint(
        info, change, busy,
        "With 2 the next picture is traced while this one is shown: more frames, one frame later.");
    const bool enabled = busy.empty() && change != nullptr && change->reason.empty();
    const float width = px(76.0F);
    lineLabel("Frames in flight", Tone::Normal,
              ImGui::GetContentRegionAvail().x - width - px(length::kGap));
    ImGui::SameLine(0.0F, px(length::kGap));
    constexpr std::array<std::string_view, 2> kCounts{"1", "2"};
    if (segments("frames", kCounts, info.value == "2" ? 1 : 0, width,
                 {.enabled = enabled, .hint = explanation})) {
        actions.setting = change->apply;
    }
}

void drawMessages(MessageLog& messages) {
    if (messages.empty()) {
        lineLabel("Messages", Tone::Normal,
                  ImGui::GetContentRegionAvail().x - textWidth("none") - px(length::kGap));
        ImGui::SameLine(0.0F, px(length::kGap));
        lineLabel("none", Tone::Secondary);
        return;
    }
    const float width = buttonWidth("Clear");
    lineLabel(std::format("Messages ({})", messages.messages().size()), Tone::Normal,
              ImGui::GetContentRegionAvail().x - width - px(length::kGap));
    ImGui::SameLine(0.0F, px(length::kGap));
    const bool clear = button("Clear##messages", width);
    for (const std::string& message : messages.messages()) {
        text(message, Tone::Error, TextSize::Small);
    }
    if (clear) {
        messages.clear();
    }
}

void drawRendering(const UiState& state, const std::string& busy, MessageLog& messages,
                   UiActions& actions) {
    sectionTitle("Rendering");
    const std::vector<SettingInfo> settings = state.settings();
    const auto with = [&](Setting setting, auto draw) {
        if (const SettingInfo* info = find(settings, setting); info != nullptr) {
            draw(*info);
        }
    };
    with(Setting::Pause, [&](const SettingInfo& info) { drawPicture(info, busy, actions); });
    with(Setting::Backend,
         [&](const SettingInfo& info) { drawList(info, "Renderer", busy, actions); });
    with(Setting::RendererGpu,
         [&](const SettingInfo& info) { drawList(info, "GPU", busy, actions); });
    with(Setting::ViewportGpu,
         [&](const SettingInfo& info) { drawList(info, "Viewport GPU", busy, actions); });
    with(Setting::FramesInFlight,
         [&](const SettingInfo& info) { drawFramesInFlight(info, busy, actions); });
    with(Setting::Vsync, [&](const SettingInfo& info) {
        drawSwitch(info, "VSync", {},
                   "Limits the frame rate to the display. Switch it off to compare renderers.",
                   actions);
    });
    with(Setting::SharedBuffer, [&](const SettingInfo& info) {
        drawSwitch(info, "Shared buffer", busy,
                   "The renderer writes straight into the memory of the viewport instead of going "
                   "through the CPU.",
                   actions);
    });
    with(Setting::SharedSemaphore, [&](const SettingInfo& info) {
        drawSwitch(info, "Shared semaphore", busy,
                   "Renderer and viewport wait for each other on the GPU instead of the CPU.",
                   actions);
    });
    drawMessages(messages);
}

}  // namespace

void ControlsPanel::draw(const UiState& state, const AssistantParts& parts, MessageLog& messages,
                         UiActions& actions) {
    if (beginScrolled("##controls", 0.0F)) {
        const std::string busy = state.busyReason();
        drawScene(state, busy, actions);
        groupGap();
        drawCamera(busy, actions);
        groupGap();
        drawRendering(state, busy, messages, actions);
        groupGap();
        if (expander("Voice and Claude", voiceOpen_)) {
            voiceOpen_ = !voiceOpen_;
        }
        if (voiceOpen_) {
            drawVoiceSection(parts);
        }
    }
    endScrolled("##controls");
}

}  // namespace rtx::ui
