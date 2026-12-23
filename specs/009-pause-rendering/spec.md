# Feature Specification: Pause Rendering

**Feature Branch**: `009-pause-rendering` | **Created**: 2026-12-23 | **Status**: Implemented

**Input**: A Pause / Resume button next to the settings that stops rendering completely while it is
not needed and continues it on the next click.

This is a small change, so the feature documents are kept to the minimum the constitution asks for.

## Requirements

- **FR-001**: The Stats panel MUST have a button "Pause" that stops rendering. While paused it is
  labelled "Resume" and continues rendering.
- **FR-002**: While paused the renderer MUST NOT trace any frame, on every backend and frame path.
  The only exception is FR-004. The last frame MUST stay visible.
- **FR-003**: Menus, panels, chat and voice input MUST keep working while paused. The window MUST be
  redrawn only after input or a few times per second; faster (about 30 times per second) while
  something shows progress: loading a model, recording, recognition, a model download.
- **FR-004**: When the visible picture is lost or no longer matches the scene or the panel, exactly
  one new frame MUST be traced and rendering stays paused. This applies to: a new size of the
  viewport panel, an opened model, another backend, renderer GPU or viewport GPU. The self-check of
  the GPU frame path after a backend or GPU change still runs. Changing the frame path or VSync needs
  no new frame.
- **FR-005**: Camera input MUST be ignored while paused, so the camera always matches the picture.
- **FR-006**: The panel MUST say that rendering is paused, and MUST NOT show a trace time or frame
  rate then. After resuming, the statistics start afresh.
- **FR-007**: Rendering starts unpaused; the state is not saved.
- **FR-008**: Scripted runs (frame dump, switch tests) MUST behave as before.

Out of scope: a hotkey, automatic pausing.

## Success Criteria

- **SC-001**: GPU load of the viewer while paused and untouched is close to zero, and returns to the
  previous level after resuming.
- **SC-002**: Every case of FR-004 leaves a correct picture, with each backend and with one and two
  frames in flight, without validation messages.
