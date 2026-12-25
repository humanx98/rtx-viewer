#pragma once

// Where the panel is and what it leaves free. Pure logic (specs/015-viewer-ui/research.md, R1).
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
    Rect panel;               // when it is open
    float freeWidth{0.0F};    // from the left edge of the window to the panel
    float pictureFree{1.0F};  // the part of the picture that the camera may use, from the left
};

// `scale`: 1 at 100 %. Lengths have the unit of `window`.
[[nodiscard]] PanelLayout layOut(Size window, float scale, bool open);

// Where the middle of the free part is in the picture: 0 in the centre, -1 at the left edge.
[[nodiscard]] constexpr float pictureShift(float pictureFree) noexcept {
    return pictureFree - 1.0F;
}

}  // namespace rtx::ui
