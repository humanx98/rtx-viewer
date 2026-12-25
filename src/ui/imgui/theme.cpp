#include "ui/imgui/theme.hpp"

#include "core/log.hpp"
#include "ui/appearance.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace rtx::ui {

namespace {

constexpr float kColorSteps = 255.0F;

// Of the only UI there is; 0: not applied yet.
float& currentScale() noexcept {
    static float scale = 0.0F;
    return scale;
}

[[nodiscard]] ImVec4 toImGui(Color color) {
    return {static_cast<float>(color.r) / kColorSteps, static_cast<float>(color.g) / kColorSteps,
            static_cast<float>(color.b) / kColorSteps, color.opacity};
}

[[nodiscard]] Color faint(Color color, float opacity) {
    color.opacity = opacity;
    return color;
}

// The default font of ImGui has no Cyrillic. Glyphs are loaded on demand, so no ranges are given.
void loadFont() {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(RTX_UI_FONT_FILE, ec) ||
        ImGui::GetIO().Fonts->AddFontFromFileTTF(RTX_UI_FONT_FILE) == nullptr) {
        core::logWarn("Cannot load the UI font {}; Ukrainian text will not be readable",
                      RTX_UI_FONT_FILE);
    }
}

void setColors(ImGuiStyle& style) {
    ImGui::StyleColorsDark(&style);
    const auto set = [&](ImGuiCol index, Color color) { style.Colors[index] = toImGui(color); };
    set(ImGuiCol_Text, graphite::kText);
    set(ImGuiCol_TextDisabled, graphite::kSecondaryText);
    set(ImGuiCol_WindowBg, graphite::kPanel);
    set(ImGuiCol_ChildBg, faint(graphite::kPanel, 0.0F));
    set(ImGuiCol_PopupBg, graphite::kPanel);
    set(ImGuiCol_Border, graphite::kBorder);
    set(ImGuiCol_FrameBg, graphite::kControl);
    set(ImGuiCol_FrameBgHovered, graphite::kControlHovered);
    set(ImGuiCol_FrameBgActive, graphite::kControlHeld);
    set(ImGuiCol_Header, graphite::kControlHeld);
    set(ImGuiCol_HeaderHovered, graphite::kControlHovered);
    set(ImGuiCol_HeaderActive, graphite::kControlHeld);
    set(ImGuiCol_ScrollbarBg, faint(graphite::kPanel, 0.0F));
    set(ImGuiCol_ScrollbarGrab, graphite::kBorder);
    set(ImGuiCol_ScrollbarGrabHovered, graphite::kSwitchOff);
    set(ImGuiCol_ScrollbarGrabActive, graphite::kSwitchOff);
    set(ImGuiCol_NavCursor, graphite::kFocus);
    set(ImGuiCol_InputTextCursor, graphite::kText);
    set(ImGuiCol_TextSelectedBg, graphite::kSwitchOff);
}

}  // namespace

float px(float length) noexcept {
    return std::round(length * currentScale());
}

void applyTheme(float scale) {
    if (scale == currentScale()) {
        return;
    }
    if (currentScale() == 0.0F) {
        loadFont();
    }
    currentScale() = scale;

    ImGuiStyle style;
    setColors(style);
    const float line = std::max(1.0F, std::floor(scale));
    style.FontSizeBase = length::kFont;
    style.FontScaleDpi = scale;
    style.DisabledAlpha = 0.45F;
    style.WindowPadding = {px(length::kPadding), px(length::kPadding)};
    style.WindowRounding = px(length::kPanelRadius);
    style.WindowBorderSize = line;
    style.WindowMinSize = {1.0F, 1.0F};
    style.ChildRounding = px(length::kControlRadius);
    style.ChildBorderSize = line;
    style.PopupRounding = px(length::kControlRadius);
    style.PopupBorderSize = line;
    style.FramePadding = {px(10.0F), px(6.0F)};
    style.FrameRounding = px(length::kControlRadius);
    style.FrameBorderSize = line;
    style.ItemSpacing = {px(length::kGap), px(length::kRowGap)};
    style.ItemInnerSpacing = {px(length::kGap), px(length::kGap)};
    style.CellPadding = {px(5.0F), px(2.0F)};
    style.ScrollbarSize = px(8.0F);
    style.ScrollbarRounding = px(4.0F);
    style.ScrollbarPadding = px(1.0F);
    style.GrabMinSize = px(16.0F);
    style.SelectableRounding = px(6.0F);
    style.InputTextCursorSize = line;
    ImGui::GetStyle() = style;
}

}  // namespace rtx::ui
