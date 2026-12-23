# Implementation Plan: Pause Rendering

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-23

## Approach

- `render::RenderPause` (`src/render/render_pause.*`): plain logic without a GPU. It decides whether
  this UI frame traces one (running, or paused with an outdated picture) and how long the main loop
  may wait for window events. Unit tested.
- `Viewport::waitEvents(timeout)`: waits for window events (`glfwWaitEventsTimeout`). The main loop
  calls it before `beginFrame` while paused. After an event a few frames follow without waiting,
  because Dear ImGui needs more than one frame to react.
- `Application` asks `RenderPause` in `renderScene` and marks the picture outdated after a model was
  added and in `refreshFramePath` (backend, renderer GPU, viewport GPU).
- One new frame instead of scaling the old one on a resize: the same mechanism is needed for the
  other cases, the picture stays sharp and has the right proportions, and no shader changes.

## GPU frame path

- Two frames in flight: the last traced frame is not on screen yet when the pause begins.
  `FramePathController::takePending` hands it over, so it is presented without tracing.
- A redraw of the UI reads the shared frame again without signalling `readDone`. The first trace
  after such a redraw therefore waits for these reads on the CPU (`waitForFrameReads`), otherwise it
  could overwrite the frame while it is being read. The same could happen after loading a model,
  which redraws the UI without tracing; the wait covers that too.

## Constitution Check

| Principle | Result |
|-----------|--------|
| II, III (isolation, decoupling) | PASS. Renderers are not changed; the new interface function uses plain types; both frame contracts are kept. |
| IV (measurable performance) | PASS. Scope and units of the trace time are unchanged. No value is shown while paused, and samples from before the pause do not enter the new average. |
| VIII (unit tests) | PASS. The decisions are in `RenderPause` with Catch2 tests; the rest is checked by running the viewer. |
| IX (assistant) | PASS. The assistant is updated in every UI frame, also while paused. |
| Platforms | PASS. No platform-specific code. |

No deviations.
