#pragma once

// Where the panel is and what it leaves free. The picture and the camera do not depend on it.
// Pure logic (specs/015-viewer-ui/research.md, R1).
namespace rtx::ui {

struct Size {
    float width{0.0F};
    float height{0.0F};
};

struct Rect {
    float x{0.0F};
    float y{0.0F};
    float width{0.0F};
    float height{0.0F};
};

struct PanelLayout {
    Rect panel;             // when it is open
    float freeWidth{0.0F};  // from the left edge of the window to the panel
    float textWidth{0.0F};  // for texts in the middle of the picture, from the left edge
};

// `scale`: 1 at 100 %. Lengths have the unit of `window`.
[[nodiscard]] PanelLayout layOut(Size window, float scale, bool open);

}  // namespace rtx::ui
