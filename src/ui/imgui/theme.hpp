#pragma once

namespace rtx::ui {

// Font, colours and lengths of "Graphite" for the UI library. Call it before a frame begins; it
// does something only when `scale` has changed.
void applyTheme(float scale);

// A length at 100 % in the present scaling, in whole pixels.
[[nodiscard]] float px(float length) noexcept;

}  // namespace rtx::ui
