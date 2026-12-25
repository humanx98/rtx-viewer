#include "ui/layout.hpp"

#include "ui/appearance.hpp"

#include <algorithm>
#include <cmath>

namespace rtx::ui {

namespace {

// An object squeezed into a strip that is narrower than this part of the window helps nobody.
constexpr float kLeastFree = 0.25F;

}  // namespace

PanelLayout layOut(Size window, float scale, bool open) {
    const float margin = std::round(length::kMargin * scale);
    const float width = std::max(1.0F, std::min(std::round(length::kPanelWidth * scale),
                                                std::floor(window.width - (2.0F * margin))));
    PanelLayout layout;
    layout.panel = {.x = std::max(0.0F, window.width - margin - width),
                    .y = margin,
                    .width = width,
                    .height = std::max(1.0F, window.height - (2.0F * margin))};
    layout.freeWidth = open ? std::max(0.0F, layout.panel.x - margin) : window.width;
    if (open && window.width > 0.0F) {
        const float part = layout.freeWidth / window.width;
        layout.pictureFree = part >= kLeastFree ? part : 1.0F;
    }
    return layout;
}

}  // namespace rtx::ui
