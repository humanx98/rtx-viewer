#include "ui/main_window.hpp"

#include "assistant/reply.hpp"
#include "ui/appearance.hpp"
#include "ui/imgui/chat_panel.hpp"
#include "ui/imgui/controls_panel.hpp"
#include "ui/imgui/theme.hpp"
#include "ui/imgui/widgets.hpp"
#include "ui/layout.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>
#include <variant>

namespace rtx::ui {

namespace {

// Windows at a fixed place that look like the panel or like nothing.
constexpr ImGuiWindowFlags kFixed =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
constexpr ImGuiWindowFlags kOverPicture =
    kFixed | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

[[nodiscard]] ImVec4 toImGui(Color color) {
    constexpr float kSteps = 255.0F;
    return {static_cast<float>(color.r) / kSteps, static_cast<float>(color.g) / kSteps,
            static_cast<float>(color.b) / kSteps, color.opacity};
}

void centeredText(ImVec2 origin, ImVec2 size, const std::string& text, Color color) {
    const float wrapWidth = std::max(px(80.0F), size.x - px(40.0F));
    const ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrapWidth);
    const ImVec2 position{std::round(origin.x + ((size.x - textSize.x) * 0.5F)),
                          std::round(origin.y + ((size.y - textSize.y) * 0.5F))};
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), position,
                                        ImGui::GetColorU32(toImGui(color)), text.c_str(), nullptr,
                                        wrapWidth);
}

[[nodiscard]] std::string waitingText(const UiState& state) {
    if (state.loadingFileName) {
        return "Loading " + *state.loadingFileName + "\u2026";
    }
    if (state.switchingToName) {
        return state.preparingText ? *state.preparingText
                                   : "Switching to " + *state.switchingToName + "\u2026";
    }
    if (state.rebuildingViewportName) {
        return "Rebuilding viewport on " + *state.rebuildingViewportName + "\u2026";
    }
    return {};
}

// What goes on in the chat, for when it is not shown.
[[nodiscard]] std::vector<std::string> backgroundWork(const AssistantParts& parts) {
    std::vector<std::string> lines;
    if (parts.claude->busy()) {
        lines.push_back(std::format("Claude is working\u2026 {:.0f} s", parts.claude->seconds()));
    }
    if (parts.sentences->busy()) {
        lines.push_back(
            std::format("The local model is working\u2026 {:.0f} s", parts.sentences->seconds()));
    }
    if (parts.assistant->loadingModel()) {
        lines.emplace_back("Loading the speech model\u2026");
    } else if (parts.assistant->recognising() > 0) {
        lines.emplace_back("Recognising speech\u2026");
    }
    if (parts.assistant->download().busy() || parts.setup->busy()) {
        lines.emplace_back("Downloading a model\u2026");
    }
    return lines;
}

}  // namespace

std::string UiState::busyReason() const {
    if (loadingFileName) {
        return "Not while a model is loading.";
    }
    if (switchingToName) {
        return "Not while the renderer is being changed.";
    }
    if (rebuildingViewportName) {
        return "Not while the viewport GPU is being changed.";
    }
    return {};
}

class MainWindow::Impl {
public:
    void prepare(float scale) {
        scale_ = scale;
        applyTheme(scale);
    }

    [[nodiscard]] UiActions draw(const UiState& state, const AssistantParts& parts,
                                 MessageLog& messages, const DrawFrameFn& drawFrame);

private:
    enum class Mode : std::uint8_t { Chat, Controls };

    [[nodiscard]] bool chatShown() const noexcept { return open_ && mode_ == Mode::Chat; }
    void drawPicture(const UiState& state, UiActions& actions, const DrawFrameFn& drawFrame);
    void moveCamera(bool hovered, bool focused, UiActions& actions) const;
    // Returns where the space below it begins.
    [[nodiscard]] float drawLabel(const UiState& state, const AssistantParts& parts) const;
    void drawMessages(MessageLog& messages, float top) const;
    [[nodiscard]] bool drawPanel(const UiState& state, const AssistantParts& parts,
                                 MessageLog& messages, UiActions& actions);
    void drawPanelButton();
    void noteChatErrors(const AssistantParts& parts, MessageLog& messages);
    void updateVoice(assistant::Assistant& assistant, bool held);

    float scale_{1.0F};
    bool open_{true};
    Mode mode_{Mode::Chat};
    PanelLayout layout_;
    ChatPanel chat_;
    ControlsPanel controls_;

    bool overPicture_{false};  // the pointer
    bool overPanel_{false};    // or a message, in the last frame
    bool wasHeld_{false};
    bool focusLost_{false};  // while the microphone button was held
    std::size_t seenEntries_{0};
    std::string seenNotice_;
};

void MainWindow::Impl::moveCamera(bool hovered, bool focused, UiActions& actions) const {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActive()) {  // the drag began on the picture
        actions.cameraInput.dragDelta = {io.MouseDelta.x, io.MouseDelta.y};
    }
    if ((hovered || (focused && !overPanel_)) && !io.WantTextInput && !io.KeyCtrl) {
        actions.cameraInput.forward = ImGui::IsKeyDown(ImGuiKey_W);
        actions.cameraInput.back = ImGui::IsKeyDown(ImGuiKey_S);
        actions.cameraInput.left = ImGui::IsKeyDown(ImGuiKey_A);
        actions.cameraInput.right = ImGui::IsKeyDown(ImGuiKey_D);
    }
}

void MainWindow::Impl::drawPicture(const UiState& state, UiActions& actions,
                                   const DrawFrameFn& drawFrame) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 size = viewport.Size;
    ImGui::SetNextWindowPos(viewport.Pos);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0.0F, 0.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
    ImGui::Begin("##picture", nullptr,
                 kFixed | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(3);

    const ImVec2 scale = io.DisplayFramebufferScale;
    actions.pictureSize = {
        static_cast<std::uint32_t>(std::max(0.0F, std::floor(size.x * scale.x))),
        static_cast<std::uint32_t>(std::max(0.0F, std::floor(size.y * scale.y)))};
    actions.pictureFree = layout_.pictureFree;

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 free{layout_.pictureFree * size.x, size.y};
    if (state.noDeviceMessage) {
        centeredText(origin, free, *state.noDeviceMessage, graphite::kText);
    } else {
        drawFrame();
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##camera", {std::max(1.0F, size.x), std::max(1.0F, size.y)});

    overPicture_ = ImGui::IsItemHovered();
    const std::string waiting = waitingText(state);
    if (!waiting.empty()) {
        constexpr ImU32 kDimmed = IM_COL32(0, 0, 0, 110);
        ImGui::GetWindowDrawList()->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y},
                                                  kDimmed);
        centeredText(origin, free, waiting, graphite::kText);
    } else if (!state.noDeviceMessage) {
        moveCamera(overPicture_, ImGui::IsWindowFocused(), actions);
    }
    ImGui::End();
}

float MainWindow::Impl::drawLabel(const UiState& state, const AssistantParts& parts) const {
    const float margin = px(length::kMargin);
    const ImVec2 padding{px(10.0F), px(3.0F)};
    const float most = layout_.freeWidth - (2.0F * margin) - (2.0F * padding.x);

    std::vector<std::string> lines;
    if (state.paused) {
        lines.emplace_back("Paused");
    } else if (state.stats.valid) {
        const std::string fps = std::format("{:.0f} FPS", state.stats.fps);
        const std::string time = std::format("{:.2f} ms", state.stats.avgGpuMs);
        const std::string both = std::format("{} \u00b7 {}", fps, time);
        if (textWidth(both, TextSize::Small) <= most) {
            lines.push_back(both);
        } else {
            lines.push_back(fps);
            lines.push_back(time);
        }
    }
    const std::size_t numbers = lines.size();
    if (!chatShown()) {
        std::ranges::move(backgroundWork(parts), std::back_inserter(lines));
    }
    if (lines.empty() || most < px(40.0F)) {
        return margin;
    }

    ImGui::SetNextWindowPos({margin, margin});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(length::kControlRadius));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0.0F, 0.0F});
    ImGui::Begin("##label", nullptr,
                 kOverPicture | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float width = std::ceil(textWidth(lines[i], TextSize::Small));
        lineLabel(lines[i], i < numbers ? Tone::Normal : Tone::Secondary, std::min(width, most),
                  TextSize::Small);
    }
    const float bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    ImGui::End();
    ImGui::PopStyleVar(3);
    return bottom + px(length::kRowGap);
}

void MainWindow::Impl::drawMessages(MessageLog& messages, float top) const {
    const float margin = px(length::kMargin);
    const float least = px(150.0F);
    const float space = layout_.freeWidth - (2.0F * margin);
    // In a very narrow window over the panel rather than not at all.
    const float all = ImGui::GetMainViewport()->Size.x - (2.0F * margin);
    const float width = std::max(1.0F, std::min(px(420.0F), space >= least ? space : all));

    std::optional<std::size_t> closed;
    const auto shown = messages.overPicture(ImGui::GetTime());
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const bool error = shown[i].error;
        ImGui::SetNextWindowPos({margin, top});
        ImGui::SetNextWindowSize({width, 0.0F});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{px(12.0F), px(6.0F)});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0.0F, 0.0F});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(length::kControlRadius));
        ImGui::PushStyleColor(ImGuiCol_WindowBg,
                              toImGui(error ? graphite::kErrorBack : graphite::kPanel));
        ImGui::PushStyleColor(ImGuiCol_Border,
                              toImGui(error ? graphite::kError : graphite::kBorder));
        ImGui::Begin(std::format("##message{}", i).c_str(), nullptr, kOverPicture);
        const float icon = px(22.0F);
        const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        const float start = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(start + px(3.0F));
        ImGui::PushTextWrapPos(right - icon - px(length::kGap));
        ImGui::PushStyleColor(ImGuiCol_Text, toImGui(error ? graphite::kError : graphite::kText));
        ImGui::TextUnformatted(shown[i].text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        const float end = ImGui::GetCursorPosY() + px(3.0F);
        ImGui::SetCursorPos({right - icon, start});
        if (iconButton("##close", Icon::Cross, 22.0F, {.hint = "Close", .look = Look::Quiet})) {
            closed = i;
        }
        ImGui::SetCursorPosY(std::max(end, ImGui::GetCursorPosY()));
        ImGui::Dummy({0.0F, 0.0F});
        top += ImGui::GetWindowSize().y + px(length::kRowGap);
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
    }
    if (closed) {
        messages.dismiss(*closed);
    }
}

bool MainWindow::Impl::drawPanel(const UiState& state, const AssistantParts& parts,
                                 MessageLog& messages, UiActions& actions) {
    bool held = false;
    ImGui::SetNextWindowPos({layout_.panel.x, layout_.panel.y});
    ImGui::SetNextWindowSize({layout_.panel.width, layout_.panel.height});
    ImGui::Begin("##panel", nullptr, kFixed | ImGuiWindowFlags_NoScrollWithMouse);
    const float minus = px(length::kControlHeight);
    constexpr std::array<std::string_view, 2> kModes{"Chat", "Controls"};
    if (const auto chosen = segments("mode", kModes, mode_ == Mode::Chat ? 0 : 1,
                                     ImGui::GetContentRegionAvail().x - minus - px(length::kGap),
                                     {.look = Look::Accent});
        chosen) {
        mode_ = *chosen == 0 ? Mode::Chat : Mode::Controls;
    }
    ImGui::SameLine(0.0F, px(length::kGap));
    if (iconButton("##collapse", Icon::Minus, length::kControlHeight,
                   {.hint = "Collapse the panel"})) {
        open_ = false;
    }
    if (mode_ == Mode::Chat) {
        ImGui::PushID("chat");
        held = chat_.draw(state, parts, actions);
        ImGui::PopID();
    } else {
        ImGui::PushID("controls");
        controls_.draw(state, parts, messages, actions);
        ImGui::PopID();
    }
    ImGui::End();
    return held;
}

void MainWindow::Impl::drawPanelButton() {
    const float width = buttonWidth("Panel");
    ImGui::SetNextWindowPos(
        {ImGui::GetMainViewport()->Size.x - px(length::kMargin) - width, px(length::kMargin)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0.0F, 0.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
    ImGui::Begin("##panel-button", nullptr,
                 kFixed | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar(2);
    if (button("Panel", width, {.hint = "Chat and controls"})) {
        open_ = true;
    }
    ImGui::End();
}

void MainWindow::Impl::noteChatErrors(const AssistantParts& parts, MessageLog& messages) {
    const auto history = parts.assistant->history();
    const assistant::Notice& notice = parts.assistant->notice();
    if (!chatShown()) {
        for (const assistant::ChatEntry& entry :
             history.subspan(std::min(seenEntries_, history.size()))) {
            if (const auto* reply = std::get_if<assistant::Reply>(&entry);
                reply != nullptr && reply->error) {
                messages.showError(assistant::plainText(*reply));
            }
        }
        if (notice.error && notice.text != seenNotice_) {
            messages.showError(notice.text);
        }
    }
    seenEntries_ = history.size();
    seenNotice_ = notice.text;
}

void MainWindow::Impl::updateVoice(assistant::Assistant& assistant, bool held) {
    if (!chatShown()) {
        // Without the button nobody holds it: the recording ends and its text waits in the field.
        wasHeld_ = false;
        focusLost_ = false;
        assistant.update(false, true);
        assistant::applyPending(assistant.draft());
        return;
    }
    if (wasHeld_ && !held) {
        chat_.focusInput();  // Enter then sends the recognised text
    }
    // The mouse button also counts as released when another window comes to the front.
    focusLost_ = ImGui::GetIO().AppFocusLost || (focusLost_ && wasHeld_);
    wasHeld_ = held;
    assistant.update(held, focusLost_);
}

UiActions MainWindow::Impl::draw(const UiState& state, const AssistantParts& parts,
                                 MessageLog& messages, const DrawFrameFn& drawFrame) {
    UiActions actions;
    const ImVec2 size = ImGui::GetMainViewport()->Size;
    layout_ = layOut({.width = size.x, .height = size.y}, scale_, open_);

    drawPicture(state, actions, drawFrame);
    const float below = drawLabel(state, parts);
    bool held = false;
    if (open_) {
        held = drawPanel(state, parts, messages, actions);
    } else {
        drawPanelButton();
    }
    noteChatErrors(parts, messages);
    drawMessages(messages, below);
    updateVoice(*parts.assistant, held);
    overPanel_ = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow |
                                        ImGuiHoveredFlags_AllowWhenBlockedByPopup) &&
                 !overPicture_;

    if (state.busyReason().empty() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
        actions.openRequested = true;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Q)) {
        actions.quitRequested = true;
    }
    return actions;
}

MainWindow::MainWindow() : impl_(std::make_unique<Impl>()) {}
MainWindow::~MainWindow() = default;

void MainWindow::prepare(float scale) {
    impl_->prepare(scale);
}

UiActions MainWindow::draw(const UiState& state, const AssistantParts& parts, MessageLog& messages,
                           const DrawFrameFn& drawFrame) {
    return impl_->draw(state, parts, messages, drawFrame);
}

}  // namespace rtx::ui
