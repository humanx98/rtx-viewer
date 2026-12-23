# Implementation Plan: The Whole Viewer Through the Chat

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Date**: 2026-12-23

## Summary

The operations layer gets operations for camera and settings behind a small interface to the running viewer, and
one history for everything. Commands, the local model and the MCP server write and read them as they do with the scene. No new
dependency.

## Structure

```text
src/scene/camera.*            + position, look at, orbit, distance, views, framing (pure math)
src/scene/scene*              + visible; steps of others in the history; depth in steps
src/operations/operation.hpp  + operations and results
src/operations/settings.*     the settings as data: values, choices, reasons (pure)
src/operations/viewer.hpp     interface: settings, camera, picture of the running viewer
src/operations/snapshot_file.*  names in snapshots/, never overwriting
src/operations/scene_operations.*  runs them; undo across all
src/app/viewer_port.cpp       the interface for Application
src/app/, src/ui/             clicks and mouse movements become steps
src/viewport/                 + whether the surface can do without VSync
src/assistant/, src/mcp/, prompts/   commands, answers, schema, tools
tools/assistant_eval/         new phrases; camera and settings in the imitation
```

```text
chat -> SceneOperations -> SceneEditor -> RendererMirror
click, drag --^    '-> Viewer (Application): camera, settings, picture
```

## Constitution Check

| Principle | Result |
|-----------|--------|
| I (toolchain, errors) | PASS. Failures are `std::expected` and appear in the chat. |
| II (isolation) | PASS. No backend changes; hidden instances are not passed to it (R6). |
| III (decoupling) | PASS. The snapshot uses the CPU frame contract. |
| IV (performance) | PASS. Scope of the measurement unchanged; snapshots are not counted. |
| V (scene model) | PASS with amendment 2.6.0: camera and settings are operations, one history. |
| VI (devices) | PASS. The same lists and reasons as in the Stats panel, from the same functions. |
| VII (dependencies) | PASS. None added. |
| VIII (unit tests) | PASS. A fake viewer; no GPU. |
| IX (assistant) | PASS with amendment 2.6.0: speech at once, off by default. |
| X (Claude, MCP) | PASS with amendment 2.6.0: camera, settings, new files in `snapshots/` only. |
| Platforms | PASS. No platform code. Linux is not tested here. |

No deviations.
