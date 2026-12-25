#include "ui/imgui/widgets.hpp"

#include "ui/imgui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace rtx::ui {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kButtonPadding = 11.0F;
constexpr float kTightPadding = 5.0F;  // the least, when a row is full
constexpr float kSmallButtonPadding = 8.0F;
constexpr float kSmallHeight = 22.0F;
constexpr std::string_view kEllipsis = "\u2026";

[[nodiscard]] ImU32 packed(Color color, float opacity = 1.0F) {
    constexpr float kSteps = 255.0F;
    return ImGui::GetColorU32(
        ImVec4{static_cast<float>(color.r) / kSteps, static_cast<float>(color.g) / kSteps,
               static_cast<float>(color.b) / kSteps, color.opacity * opacity});
}

[[nodiscard]] Color colorOf(Tone tone) {
    switch (tone) {
    case Tone::Error:
        return graphite::kError;
    case Tone::Secondary:
        return graphite::kSecondaryText;
    case Tone::Normal:
        break;
    }
    return graphite::kText;
}

// Labels end where the id begins.
[[nodiscard]] std::string_view visible(std::string_view label) {
    return label.substr(0, label.find("##"));
}

[[nodiscard]] float widthOf(std::string_view text) {
    return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
}

[[nodiscard]] bool startsCharacter(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
}

// `text`, shortened with "…" when it is wider than `width`.
[[nodiscard]] std::string fitted(std::string_view text, float width) {
    if (widthOf(text) <= width) {
        return std::string{text};
    }
    const float left = width - widthOf(kEllipsis);
    std::size_t end = text.size();
    while (end > 0 && (!startsCharacter(text[end < text.size() ? end : 0]) ||
                       widthOf(text.substr(0, end)) > left)) {
        --end;
    }
    while (end > 0 && text[end - 1] == ' ') {
        --end;
    }
    return std::string{text.substr(0, end)}.append(kEllipsis);
}

struct Box {
    ImVec2 min;
    ImVec2 max;

    [[nodiscard]] float width() const { return max.x - min.x; }
    [[nodiscard]] float height() const { return max.y - min.y; }
    [[nodiscard]] ImVec2 center() const { return {(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F}; }
};

enum class Align : std::uint8_t { Left, Center };

// One line of text in the vertical middle of `box`. Returns whether all of it fitted.
bool lineIn(ImDrawList& list, const Box& box, std::string_view text, ImU32 color, Align align) {
    const std::string shown = fitted(text, box.width());
    const float space = box.width() - widthOf(shown);
    const ImVec2 position{
        align == Align::Center ? std::round(box.min.x + (std::max(0.0F, space) * 0.5F)) : box.min.x,
        std::round(box.min.y + ((box.height() - ImGui::GetFontSize()) * 0.5F))};
    list.AddText(position, color, shown.data(), shown.data() + shown.size());
    return shown.size() == text.size();
}

struct Pressed {
    Box box;
    bool clicked{false};
    bool hovered{false};
    bool held{false};
};

// The behaviour of every control; draws only the frame for the keyboard.
[[nodiscard]] Pressed pressable(std::string_view id, ImVec2 size, bool enabled, bool byKeyboard) {
    Pressed result;
    const std::string name{id};
    size = {std::max(1.0F, size.x), std::max(1.0F, size.y)};
    ImGui::BeginDisabled(!enabled);
    result.clicked = ImGui::InvisibleButton(
        name.c_str(), size, byKeyboard ? ImGuiButtonFlags_EnableNav : ImGuiButtonFlags_None);
    result.hovered = ImGui::IsItemHovered();
    result.held = ImGui::IsItemActive();
    result.box = {.min = ImGui::GetItemRectMin(), .max = ImGui::GetItemRectMax()};
    ImGui::EndDisabled();
    return result;
}

[[nodiscard]] float lineThickness() {
    return ImGui::GetStyle().FrameBorderSize;
}

struct Colors {
    Color back;
    Color text;
    bool border{false};
    float opacity{1.0F};  // of the back
};

[[nodiscard]] Colors colorsOf(Look look, bool hovered, bool held) {
    const auto back = [&](Color usual, Color under, Color down) {
        if (held) {
            return down;
        }
        return hovered ? under : usual;
    };
    switch (look) {
    case Look::Accent:
        return {.back = back(graphite::kAccent, graphite::kAccentHovered, graphite::kAccentHeld),
                .text = graphite::kTextOnAccent};
    case Look::Recording:
        return {.back = graphite::kRecording, .text = graphite::kKnob};
    case Look::Quiet:
        return {.back = graphite::kControlHovered,
                .text = hovered || held ? graphite::kText : graphite::kSecondaryText,
                .opacity = hovered || held ? 1.0F : 0.0F};
    case Look::Normal:
        break;
    }
    return {.back = back(graphite::kControl, graphite::kControlHovered, graphite::kControlHeld),
            .text = graphite::kText,
            .border = true};
}

void drawBack(ImDrawList& list, const Box& box, const Colors& colors, float radius) {
    if (colors.opacity > 0.0F) {
        list.AddRectFilled(box.min, box.max, packed(colors.back, colors.opacity), radius);
    }
    const bool focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
    if (colors.border || focused) {
        list.AddRect(box.min, box.max, packed(focused ? graphite::kFocus : graphite::kBorder),
                     radius, ImDrawFlags_None, lineThickness());
    }
}

// Icons are drawn on a grid of 16 x 16 around the middle.
void drawIcon(ImDrawList& list, Icon icon, ImVec2 middle, float size, ImU32 color) {
    const float unit = size / 16.0F;
    const float thick = std::max(1.0F, 1.6F * unit);
    const auto at = [&](float x, float y) {
        return ImVec2{middle.x + (x * unit), middle.y + (y * unit)};
    };
    const auto lines = [&](std::initializer_list<ImVec2> points) {
        for (const ImVec2& point : points) {
            list.PathLineTo(point);
        }
        list.PathStroke(color, ImDrawFlags_None, thick);
    };
    switch (icon) {
    case Icon::Minus:
        lines({at(-5.0F, 0.0F), at(5.0F, 0.0F)});
        break;
    case Icon::Microphone:
        list.AddRectFilled(at(-2.5F, -7.0F), at(2.5F, 2.0F), color, 2.5F * unit);
        list.PathArcTo(at(0.0F, -0.5F), 5.0F * unit, 0.0F, kPi);
        list.PathStroke(color, ImDrawFlags_None, thick);
        lines({at(0.0F, 4.5F), at(0.0F, 7.0F)});
        lines({at(-2.5F, 7.0F), at(2.5F, 7.0F)});
        break;
    case Icon::ArrowUp:
        lines({at(0.0F, 6.0F), at(0.0F, -5.0F)});
        lines({at(-4.5F, -1.0F), at(0.0F, -5.5F), at(4.5F, -1.0F)});
        break;
    case Icon::Check:
        lines({at(-5.0F, 0.5F), at(-1.5F, 4.0F), at(5.5F, -4.0F)});
        break;
    case Icon::Copy:
        list.AddRect(at(-2.0F, -2.0F), at(6.0F, 6.0F), color, 1.5F * unit, ImDrawFlags_None, thick);
        lines(
            {at(-4.0F, 2.0F), at(-6.0F, 2.0F), at(-6.0F, -6.0F), at(2.0F, -6.0F), at(2.0F, -4.0F)});
        break;
    case Icon::ChevronDown:
        lines({at(-4.0F, -2.0F), at(0.0F, 2.0F), at(4.0F, -2.0F)});
        break;
    case Icon::ChevronRight:
        lines({at(-2.0F, -4.0F), at(2.0F, 0.0F), at(-2.0F, 4.0F)});
        break;
    case Icon::Cross:
        lines({at(-4.0F, -4.0F), at(4.0F, 4.0F)});
        lines({at(4.0F, -4.0F), at(-4.0F, 4.0F)});
        break;
    }
}

[[nodiscard]] Pressed iconPressable(std::string_view id, Icon icon, float size,
                                    const Options& options, bool byKeyboard) {
    const float side = px(size);
    const Pressed pressed = pressable(id, {side, side}, options.enabled, byKeyboard);
    ImGui::BeginDisabled(!options.enabled);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const Colors colors = colorsOf(options.look, pressed.hovered, pressed.held);
    drawBack(list, pressed.box, colors, std::min(px(length::kControlRadius), side * 0.3F));
    drawIcon(list, icon, pressed.box.center(), std::round(side * 0.52F), packed(colors.text));
    ImGui::EndDisabled();
    hint(options.hint);
    return pressed;
}

[[nodiscard]] bool drawButton(std::string_view label, ImVec2 size, float padding,
                              const Options& options) {
    const Pressed pressed = pressable(label, size, options.enabled, true);
    ImGui::BeginDisabled(!options.enabled);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const Colors colors = colorsOf(options.look, pressed.hovered, pressed.held);
    drawBack(list, pressed.box, colors, px(options.small ? 6.0F : length::kControlRadius));
    Box inside = pressed.box;
    inside.min.x += padding;
    inside.max.x -= padding;
    const std::string_view shown = visible(label);
    const bool complete = lineIn(list, inside, shown, packed(colors.text), Align::Center);
    ImGui::EndDisabled();
    hint(options.hint.empty() && !complete ? shown : options.hint);
    return pressed.clicked;
}

}  // namespace

void text(std::string_view text, Tone tone, TextSize size) {
    if (size == TextSize::Small) {
        ImGui::PushFont(nullptr, length::kSmallFont);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, packed(colorOf(tone)));
    ImGui::PushTextWrapPos(0.0F);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (size == TextSize::Small) {
        ImGui::PopFont();
    }
}

float textWidth(std::string_view text, TextSize size) {
    if (size == TextSize::Normal) {
        return widthOf(text);
    }
    ImGui::PushFont(nullptr, length::kSmallFont);
    const float width = widthOf(text);
    ImGui::PopFont();
    return width;
}

void sectionTitle(std::string_view title) {
    text(title, Tone::Secondary, TextSize::Small);
}

void hint(std::string_view text) {
    if (text.empty() ||
        !ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        return;
    }
    // Not dimmed when it belongs to something that is.
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{px(10.0F), px(8.0F)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(length::kControlRadius));
    if (ImGui::BeginTooltip()) {
        ImGui::PushFont(nullptr, length::kSmallFont);
        ImGui::PushTextWrapPos(px(280.0F));
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(3);
}

float buttonWidth(std::string_view label, bool small) {
    return std::ceil(textWidth(visible(label), small ? TextSize::Small : TextSize::Normal)) +
           (2.0F * px(small ? kSmallButtonPadding : kButtonPadding));
}

bool button(std::string_view label, float width, const Options& options) {
    const ImVec2 size{width > 0.0F ? width : buttonWidth(label, options.small),
                      px(options.small ? kSmallHeight : length::kControlHeight)};
    if (options.small) {
        ImGui::PushFont(nullptr, length::kSmallFont);
    }
    const bool clicked = drawButton(label, size, px(kTightPadding), options);
    if (options.small) {
        ImGui::PopFont();
    }
    return clicked;
}

bool iconButton(std::string_view id, Icon icon, float size, const Options& options) {
    return iconPressable(id, icon, size, options, true).clicked;
}

bool holdButton(std::string_view id, Icon icon, float size, const Options& options) {
    // No key may hold it (specs/008-assistant-panel, FR-006).
    return iconPressable(id, icon, size, options, false).held;
}

std::optional<std::size_t> buttonRow(std::span<const RowButton> buttons) {
    const float available = ImGui::GetContentRegionAvail().x;
    const float gap = px(length::kGap);
    const float least = 2.0F * px(kTightPadding);
    std::optional<std::size_t> clicked;
    for (std::size_t first = 0; first < buttons.size();) {
        // As many as fit in this line.
        float needed = 0.0F;
        std::size_t end = first;
        while (end < buttons.size()) {
            const float more = std::ceil(widthOf(visible(buttons[end].label))) + least +
                               (end == first ? 0.0F : gap);
            if (end > first && needed + more > available) {
                break;
            }
            needed += more;
            ++end;
        }
        // What is left is shared equally; rounding is taken up by the last one.
        const float extra =
            std::max(0.0F, std::floor((available - needed) / static_cast<float>(end - first)));
        const float start = ImGui::GetCursorPosX();
        for (std::size_t i = first; i < end; ++i) {
            if (i > first) {
                ImGui::SameLine(0.0F, gap);
            }
            const float width = i + 1 == end
                                    ? available - (ImGui::GetCursorPosX() - start)
                                    : std::ceil(widthOf(visible(buttons[i].label))) + least + extra;
            if (drawButton(buttons[i].label, {width, px(length::kControlHeight)}, px(kTightPadding),
                           buttons[i].options)) {
                clicked = i;
            }
        }
        first = end;
    }
    return clicked;
}

std::optional<std::size_t> segments(std::string_view id, std::span<const std::string_view> labels,
                                    std::size_t selected, float width, const Options& options) {
    std::optional<std::size_t> clicked;
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float height = px(length::kControlHeight);
    const float inset = px(2.0F);
    const float radius = px(length::kControlRadius);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const Box all{.min = origin, .max = {origin.x + width, origin.y + height}};
    ImGui::PushID(id.data(), id.data() + id.size());
    ImGui::BeginGroup();
    ImGui::BeginDisabled(!options.enabled);
    list.AddRectFilled(all.min, all.max, packed(graphite::kControl), radius);
    list.AddRect(all.min, all.max, packed(graphite::kBorder), radius, ImDrawFlags_None,
                 lineThickness());
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto count = static_cast<float>(labels.size());
        const float left = std::round(width * static_cast<float>(i) / count);
        const float right = std::round(width * static_cast<float>(i + 1) / count);
        if (i > 0) {
            ImGui::SameLine(0.0F, 0.0F);
        }
        ImGui::SetCursorScreenPos({origin.x + left, origin.y});
        const Pressed pressed = pressable(labels[i], {right - left, height}, options.enabled, true);
        const Box part{.min = {pressed.box.min.x + inset, pressed.box.min.y + inset},
                       .max = {pressed.box.max.x - inset, pressed.box.max.y - inset}};
        const bool accent = options.look == Look::Accent;
        Color textColor = graphite::kSecondaryText;
        if (i == selected) {
            list.AddRectFilled(part.min, part.max,
                               packed(accent ? graphite::kAccent : graphite::kSwitchOff),
                               radius - inset);
            textColor = accent ? graphite::kTextOnAccent : graphite::kText;
        } else if (pressed.hovered) {
            list.AddRectFilled(part.min, part.max, packed(graphite::kControlHovered),
                               radius - inset);
            textColor = graphite::kText;
        }
        if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
            list.AddRect(part.min, part.max, packed(graphite::kFocus), radius - inset,
                         ImDrawFlags_None, lineThickness());
        }
        lineIn(list, part, visible(labels[i]), packed(textColor), Align::Center);
        if (pressed.clicked && i != selected) {
            clicked = i;
        }
    }
    ImGui::EndDisabled();
    ImGui::EndGroup();
    ImGui::PopID();
    hint(options.hint);
    return clicked;
}

bool toggle(std::string_view label, bool on, const Options& options) {
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = px(24.0F);
    const Pressed pressed = pressable(label, {width, height}, options.enabled, true);
    // The knob slides.
    float& position = *ImGui::GetStateStorage()->GetFloatRef(ImGui::GetItemID(), on ? 1.0F : 0.0F);
    const float step = ImGui::GetIO().DeltaTime * 9.0F;
    position = on ? std::min(1.0F, position + step) : std::max(0.0F, position - step);

    ImGui::BeginDisabled(!options.enabled);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 size{px(34.0F), px(20.0F)};
    const float middle = std::round(pressed.box.center().y);
    const Box track{.min = {pressed.box.max.x - size.x, middle - (size.y * 0.5F)},
                    .max = {pressed.box.max.x, middle + (size.y * 0.5F)}};
    const float radius = size.y * 0.5F;
    list.AddRectFilled(track.min, track.max, packed(graphite::kSwitchOff), radius);
    list.AddRectFilled(track.min, track.max, packed(graphite::kAccent, position), radius);
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
        list.AddRect(track.min, track.max, packed(graphite::kFocus), radius, ImDrawFlags_None,
                     lineThickness());
    }
    const float travel = size.x - size.y;
    list.AddCircleFilled({track.min.x + radius + (travel * position), middle}, radius - px(3.0F),
                         packed(graphite::kKnob));
    const Box place{.min = pressed.box.min,
                    .max = {track.min.x - px(length::kGap), pressed.box.max.y}};
    const std::string_view shown = visible(label);
    const bool complete = lineIn(list, place, shown, packed(graphite::kText), Align::Left);
    ImGui::EndDisabled();
    hint(options.hint.empty() && !complete ? shown : options.hint);
    return pressed.clicked;
}

std::optional<std::size_t> choiceList(std::string_view label, std::span<const Choice> choices,
                                      std::optional<std::size_t> selected, const Options& options) {
    std::optional<std::size_t> clicked;
    ImGui::PushID(label.data(), label.data() + label.size());
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{px(length::kGap), px(4.0F)});
    text(visible(label), Tone::Secondary, TextSize::Small);
    ImGui::BeginDisabled(!options.enabled);

    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const Box field{.min = origin,
                    .max = {origin.x + width, origin.y + px(length::kControlHeight)}};
    const std::string_view shown = selected ? std::string_view{choices[*selected].text} : "none";

    const float itemPadding = px(8.0F);
    float widest = 0.0F;
    for (const Choice& choice : choices) {
        widest = std::max(widest, widthOf(choice.text));
    }
    const float most = ImGui::GetMainViewport()->Size.x - (2.0F * px(length::kMargin));
    const float popupPadding = px(5.0F);
    const float itemWidth =
        std::min(std::max(widest + (2.0F * itemPadding), width - (2.0F * popupPadding)),
                 most - (2.0F * popupPadding) - ImGui::GetStyle().ScrollbarSize);

    ImGui::SetNextItemWidth(width);
    // The popup takes its sides from the padding of the field, which is drawn empty.
    ImGui::PushStyleVar(
        ImGuiStyleVar_FramePadding,
        ImVec2{popupPadding, (px(length::kControlHeight) - ImGui::GetFontSize()) * 0.5F});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{popupPadding, popupPadding});
    const bool open = ImGui::BeginCombo(
        "##list", "", ImGuiComboFlags_NoArrowButton | ImGuiComboFlags_HeightLarge);
    ImGui::PopStyleVar(2);
    // Over the empty field, which belongs to the window of the panel.
    const float arrow = px(18.0F);
    const bool complete = lineIn(list,
                                 {.min = {field.min.x + px(10.0F), field.min.y},
                                  .max = {field.max.x - arrow - px(8.0F), field.max.y}},
                                 shown, packed(graphite::kText), Align::Left);
    drawIcon(list, Icon::ChevronDown,
             {field.max.x - px(8.0F) - (arrow * 0.5F), (field.min.y + field.max.y) * 0.5F},
             px(14.0F), packed(graphite::kSecondaryText));
    if (open) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0.0F, px(2.0F)});
        for (std::size_t i = 0; i < choices.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));  // names may repeat
            const bool possible = choices[i].reason.empty();
            const Pressed pressed = pressable("##choice", {itemWidth, px(28.0F)}, possible, true);
            ImGui::BeginDisabled(!possible);
            ImDrawList& popup = *ImGui::GetWindowDrawList();
            const bool isSelected = selected == i;
            if (isSelected || pressed.hovered || ImGui::IsItemFocused()) {
                popup.AddRectFilled(
                    pressed.box.min, pressed.box.max,
                    packed(isSelected ? graphite::kSwitchOff : graphite::kControlHovered),
                    px(6.0F));
            }
            const bool whole = lineIn(popup,
                                      {.min = {pressed.box.min.x + itemPadding, pressed.box.min.y},
                                       .max = {pressed.box.max.x - itemPadding, pressed.box.max.y}},
                                      choices[i].text, packed(graphite::kText), Align::Left);
            ImGui::EndDisabled();
            hint(possible ? std::string_view{whole ? "" : choices[i].text}
                          : std::string_view{choices[i].reason});
            if (pressed.clicked) {
                ImGui::CloseCurrentPopup();
                if (!isSelected) {
                    clicked = i;
                }
            }
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (!open) {
        hint(options.hint.empty() && !complete ? shown : options.hint);
    }
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    ImGui::PopID();
    return clicked;
}

bool expander(std::string_view label, bool open) {
    const Pressed pressed = pressable(
        label, {ImGui::GetContentRegionAvail().x, px(length::kControlHeight)}, true, true);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    drawBack(list, pressed.box, colorsOf(Look::Normal, pressed.hovered, pressed.held),
             px(length::kControlRadius));
    const float icon = px(14.0F);
    const float right = pressed.box.max.x - px(10.0F);
    lineIn(list,
           {.min = {pressed.box.min.x + px(10.0F), pressed.box.min.y},
            .max = {right - icon - px(4.0F), pressed.box.max.y}},
           visible(label), packed(graphite::kText), Align::Left);
    drawIcon(list, open ? Icon::ChevronDown : Icon::ChevronRight,
             {right - (icon * 0.5F), pressed.box.center().y}, icon,
             packed(graphite::kSecondaryText));
    return pressed.clicked;
}

bool beginScrolled(std::string_view id, float height) {
    // The bar goes into the padding of the panel, so that the rows keep their width.
    const std::string name{id};
    const ImGuiID key = ImGui::GetID(name.c_str());
    const bool scrolls = ImGui::GetStateStorage()->GetBool(key);
    const float width =
        ImGui::GetContentRegionAvail().x + (scrolls ? ImGui::GetStyle().ScrollbarSize : 0.0F);
    return ImGui::BeginChild(name.c_str(), ImVec2{width, height});
}

void endScrolled(std::string_view id) {
    const bool scrolls = ImGui::GetScrollMaxY() > 0.0F;
    ImGui::EndChild();
    const std::string name{id};
    ImGui::GetStateStorage()->SetBool(ImGui::GetID(name.c_str()), scrolls);
}

void groupGap() {
    ImGui::Dummy({1.0F, px(1.0F)});
}

void progressBar(float fraction, std::string_view label) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const Box box{.min = origin,
                  .max = {origin.x + ImGui::GetContentRegionAvail().x, origin.y + px(22.0F)}};
    ImGui::Dummy({box.width(), box.height()});
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float radius = px(6.0F);
    list.AddRectFilled(box.min, box.max, packed(graphite::kControl), radius);
    list.PushClipRect(
        box.min, {box.min.x + (box.width() * std::clamp(fraction, 0.0F, 1.0F)), box.max.y}, true);
    list.AddRectFilled(box.min, box.max, packed(graphite::kSwitchOff), radius);
    list.PopClipRect();
    ImGui::PushFont(nullptr, length::kSmallFont);
    lineIn(list, box, label, packed(graphite::kText), Align::Center);
    ImGui::PopFont();
}

void levelBar(float level, float width) {
    const float height = px(length::kControlHeight);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy({std::max(1.0F, width), height});
    const float half = px(3.0F);
    const float middle = std::round(origin.y + (height * 0.5F));
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled({origin.x, middle - half}, {origin.x + width, middle + half},
                       packed(graphite::kControlHeld), half);
    list.AddRectFilled({origin.x, middle - half},
                       {origin.x + (width * std::clamp(level, 0.0F, 1.0F)), middle + half},
                       packed(graphite::kRecording), half);
}

void lineLabel(std::string_view label, Tone tone, float width, TextSize size) {
    const bool small = size == TextSize::Small;
    if (small) {
        ImGui::PushFont(nullptr, length::kSmallFont);
    }
    const float wide = width > 0.0F ? width : std::ceil(widthOf(label));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const Box box{
        .min = origin,
        .max = {origin.x + wide, origin.y + px(small ? kSmallHeight : length::kControlHeight)}};
    ImGui::Dummy({std::max(1.0F, wide), box.height()});
    const bool complete =
        lineIn(*ImGui::GetWindowDrawList(), box, label, packed(colorOf(tone)), Align::Left);
    if (small) {
        ImGui::PopFont();
    }
    if (!complete) {
        hint(label);
    }
}

void lineIcon(Icon icon) {
    const float side = px(14.0F);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float height = px(kSmallHeight);
    ImGui::Dummy({side, height});
    drawIcon(*ImGui::GetWindowDrawList(), icon,
             {origin.x + (side * 0.5F), std::round(origin.y + (height * 0.5F))}, side,
             packed(graphite::kSecondaryText));
}

}  // namespace rtx::ui
