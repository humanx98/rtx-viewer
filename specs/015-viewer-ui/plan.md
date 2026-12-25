# Implementation Plan: Viewer UI with a Floating Panel

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Date**: 2026-12-25

## Summary

The dock layout with three panels becomes a picture in the whole window with a floating panel. The controls are built from the
descriptions of the settings that the operations have since feature 013. No new dependency.

## Structure

```text
src/ui/layout.*, messages.*, chat_view.*   what is where, errors over the picture, folding; no UI library (rtx_ui_logic)
src/ui/imgui/theme.*, widgets.*            Graphite; buttons, switches, lists, icons
src/ui/imgui/chat_panel.*, controls_panel.*, voice_section.*, main_window.*
src/scene/camera.*, src/render/renderer.hpp   shift of the picture
src/scene/scene_editor.*, src/operations/  newest change, undo of one certain change
src/assistant/                             number of changes, turn and mark of a reply
src/viewport/                              scaling, size of the window; the font moves to src/ui/imgui
src/app/                                   clicks -> operations
```

## Constitution Check

| Principle | Result |
|-----------|--------|
| II (isolation) | PASS. The shift is part of the matrices that every backend gets. |
| III (decoupling) | PASS. One picture, no new shared resource. |
| IV (performance) | PASS. The scope of the measurement is the same. The picture is larger, so numbers of before are not comparable; the README says so. |
| V (scene model) | PASS with amendment 2.8.0: buttons for opening, clearing, undo and camera besides the Assistant. |
| VI (devices) | PASS. All devices are listed, with the reason. |
| VII (dependencies) | PASS. Roboto as approved; drawn icons. |
| VIII (unit tests) | PASS. Layout, folding, shift and undo are tested without a display. |
| IX (assistant) | PASS with amendment 2.8.0: the buttons of `Controls`. Activity on the GPU is shown over the picture. |
| X (Claude) | PASS with amendment 2.8.0: commands may be folded after the answer. |
| Stack | PASS with amendment 2.8.0: the picture fills the window instead of a dockable panel. |
| Platforms | PASS. Scaling differs only inside the window library. Linux is not tested here. |

No deviations.
