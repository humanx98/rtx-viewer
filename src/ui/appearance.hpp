#pragma once

#include <cstdint>

// The style "Graphite": colours and lengths, for whatever library draws them
// (specs/015-viewer-ui/contracts/ui.md).
namespace rtx::ui {

struct Color {
    std::uint8_t r{0};
    std::uint8_t g{0};
    std::uint8_t b{0};
    float opacity{1.0F};
};

namespace graphite {
inline constexpr Color kPanel{.r = 0x1E, .g = 0x20, .b = 0x26};
inline constexpr Color kControl{.r = 0x2B, .g = 0x2D, .b = 0x35};
inline constexpr Color kControlHovered{.r = 0x35, .g = 0x37, .b = 0x41};
inline constexpr Color kControlHeld{.r = 0x3D, .g = 0x3F, .b = 0x48};
inline constexpr Color kBorder{.r = 0x3D, .g = 0x3F, .b = 0x48};
inline constexpr Color kFocus{.r = 0xA0, .g = 0xA2, .b = 0xAD};
inline constexpr Color kText{.r = 0xE8, .g = 0xE8, .b = 0xEC};
inline constexpr Color kSecondaryText{.r = 0xA0, .g = 0xA2, .b = 0xAD};
inline constexpr Color kAccent{.r = 0xF0, .g = 0x8A, .b = 0x35};
inline constexpr Color kAccentHovered{.r = 0xF7, .g = 0x9D, .b = 0x51};
inline constexpr Color kAccentHeld{.r = 0xD9, .g = 0x79, .b = 0x29};
inline constexpr Color kTextOnAccent{.r = 0x2A, .g = 0x17, .b = 0x05};
inline constexpr Color kSwitchOff{.r = 0x4A, .g = 0x4D, .b = 0x59};
inline constexpr Color kKnob{.r = 0xF4, .g = 0xF4, .b = 0xF6};
inline constexpr Color kError{.r = 0xFF, .g = 0x6B, .b = 0x66};
inline constexpr Color kErrorBack{.r = 0x3A, .g = 0x1C, .b = 0x20};
inline constexpr Color kRecording{.r = 0xD6, .g = 0x3B, .b = 0x3B};
}  // namespace graphite

// Pixels at a scaling of 100 %.
namespace length {
inline constexpr float kFont = 15.0F;
inline constexpr float kSmallFont = 13.0F;
inline constexpr float kPanelWidth = 256.0F;
inline constexpr float kMargin = 12.0F;
inline constexpr float kPadding = 12.0F;  // inside the panel
inline constexpr float kControlRadius = 8.0F;
inline constexpr float kPanelRadius = 12.0F;
inline constexpr float kRowGap = 9.0F;
inline constexpr float kGap = 6.0F;  // between things in a row
inline constexpr float kControlHeight = 30.0F;
}  // namespace length

}  // namespace rtx::ui
