#pragma once

#include "ui/appearance.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// The controls of the panel. Only their implementation knows how they look and which library draws
// them; text is always in the vertical middle and ends with "…" when it does not fit.
namespace rtx::ui {

enum class Icon : std::uint8_t {
    Minus,
    Microphone,
    ArrowUp,
    Check,
    Copy,
    ChevronDown,
    ChevronRight,
    Cross,
};
enum class Look : std::uint8_t {
    Normal,
    Accent,
    Recording,
    Quiet,  // only the text or the icon until the pointer is over it
};
enum class Tone : std::uint8_t { Normal, Secondary, Error };
enum class TextSize : std::uint8_t { Normal, Small };

struct Options {
    bool enabled{true};
    // Named initialisers may leave these out only if they have an initialiser here.
    // NOLINTNEXTLINE(readability-redundant-member-init)
    std::string_view hint = {};  // on hover, also when it is not enabled
    Look look{Look::Normal};
    bool small{false};  // a button in a line of small text
};

// --- Text ---
void text(std::string_view text, Tone tone = Tone::Normal, TextSize size = TextSize::Normal);
[[nodiscard]] float textWidth(std::string_view text, TextSize size = TextSize::Normal);
// The title of a group of controls.
void sectionTitle(std::string_view title);
// Shows `text` when the pointer rests on the control that was drawn last.
void hint(std::string_view text);

// --- Buttons; true when clicked. Ids are text after "##", or the label. ---
// `width` 0: as wide as the label needs.
[[nodiscard]] bool button(std::string_view label, float width = 0.0F, const Options& options = {});
[[nodiscard]] float buttonWidth(std::string_view label, bool small = false);
[[nodiscard]] bool iconButton(std::string_view id, Icon icon, float size,
                              const Options& options = {});
// Without the keyboard. Returns whether it is held.
[[nodiscard]] bool holdButton(std::string_view id, Icon icon, float size, const Options& options);

struct RowButton {
    std::string_view label;
    Options options = {};
};
// Buttons that fill the line together; labels that do not fit in one line go to the next. Returns
// the one that was clicked.
[[nodiscard]] std::optional<std::size_t> buttonRow(std::span<const RowButton> buttons);

// --- Choices ---
// Parts next to each other, one of them selected. Returns a part that was clicked and is not
// selected. `options.look` Accent: the selected one is orange.
[[nodiscard]] std::optional<std::size_t> segments(std::string_view id,
                                                  std::span<const std::string_view> labels,
                                                  std::size_t selected, float width,
                                                  const Options& options = {});

// A line with a switch at the right; true when it was clicked.
[[nodiscard]] bool toggle(std::string_view label, bool on, const Options& options = {});

struct Choice {
    std::string text;
    // NOLINTNEXTLINE(readability-redundant-member-init)
    std::string reason = {};  // why it cannot be chosen; empty: it can
};
// A list that opens on a click, with `label` above it. Returns a choice that was clicked and is not
// selected.
[[nodiscard]] std::optional<std::size_t> choiceList(std::string_view label,
                                                    std::span<const Choice> choices,
                                                    std::optional<std::size_t> selected,
                                                    const Options& options = {});

// A line that shows and hides what is below it; true when it was clicked.
[[nodiscard]] bool expander(std::string_view label, bool open);

// --- Other ---
// An area of the width of the panel that scrolls when its content is higher. `height` 0: down to
// the bottom. Call endScrolled() whatever the result is.
[[nodiscard]] bool beginScrolled(std::string_view id, float height);
void endScrolled(std::string_view id);
// A little more space before the next group.
void groupGap();
void progressBar(float fraction, std::string_view label);
// How loud the microphone is; for a line of the height of a control.
void levelBar(float level, float width);
// A label at the left of a line whose control follows with sameLine(); it is as high as a control
// or, when small, as a small button.
void lineLabel(std::string_view label, Tone tone = Tone::Normal, float width = 0.0F,
               TextSize size = TextSize::Normal);
// A small icon in a line of small text; nothing happens on a click.
void lineIcon(Icon icon);

}  // namespace rtx::ui
