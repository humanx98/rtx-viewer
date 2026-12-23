# Implementation Plan: VSync by Default

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-23

## Approach

`Viewport` gets `vsync()` (the mode in use) and `setVsync(bool)`. The setter stores the choice and
marks the swapchain for recreation, so the next `beginFrame` goes through the path a window resize
already uses; the device, shared frames and renderer are not touched. The UI reads the mode through
`UiState::vsync` and asks for a change through `UiActions::requestedVsync`.

## Constitution Check

| Principle | Result |
|-----------|--------|
| II, III (isolation, decoupling) | PASS. The new interface functions use plain types; renderers are not changed. |
| IV (measurable performance) | PASS. Scope and units of the trace time are unchanged for every backend. With vsync on the GPU may lower its clocks, so the values are longer (see [validation.md](validation.md)); the README and the tooltip say to switch it off for comparisons. |
| VIII (unit tests) | PASS. No new CPU logic beyond reading one variable; presentation is checked by running the viewer. |
| Platforms | PASS. No platform-specific code. FIFO is available on every Vulkan surface; a missing unsynchronised mode is visible in the checkbox (FR-004). |

No deviations.
