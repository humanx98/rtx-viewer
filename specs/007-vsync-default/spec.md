# Feature Specification: VSync by Default

**Feature Branch**: `007-vsync-default` | **Created**: 2026-12-23 | **Status**: Implemented

**Input**: The viewer renders at an unlimited frame rate by default (about 1000 FPS), which makes
the user's laptop loud. Turn vsync on by default and add a toggle for it in the UI.

This is a small change, so the feature documents are kept to the minimum the constitution asks for.

## Requirements

- **FR-001**: Without any option the frame rate MUST follow the display refresh (vsync on).
- **FR-002**: The Viewport section of the Stats panel MUST have a "VSync" checkbox that switches
  vsync at run time. The scene, camera, renderer and GPU frame path MUST survive the switch.
- **FR-003**: `RTX_VIEWER_VSYNC=1` and `=0` MUST force vsync on and off at startup; unset or any
  other value means the default (on).
- **FR-004**: The checkbox MUST show the mode in use: when the surface offers no unsynchronised
  mode it stays on.
- **FR-005**: The choice MUST be kept when the viewport moves to another GPU.
- **FR-006**: The README MUST tell the user to switch vsync off for benchmarking.

Out of scope: a numeric frame rate limit, saving the choice between runs.

## Success Criteria

- **SC-001**: With vsync on the measured frame rate matches the display refresh; with vsync off it
  is unlimited.
- **SC-002**: Scripted runs (frame dump, backend and viewport switch tests) finish with vsync on and
  give the same image as with vsync off.
