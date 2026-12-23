# Implementation Plan: Scene Operations and Text Commands

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Date**: 2026-12-23

## Summary

A CPU-only layer of scene operations with undo, functions for meshes and instances in the `Renderer`
interface with real instancing on all backends, and a thin command parser in the Assistant chat. No new dependency.

## Structure

```text
src/scene/transform.*         position, rotation, scale <-> instance matrix; box in the scene
src/scene/names.*             name rules, unique names, comparison without case
src/scene/scene.*             meshes and their instances
src/scene/mesh_source.*       where a mesh came from; fingerprint
src/scene/model_catalog.*     models by name in assets/ and the samples
src/scene/scene_editor.*      synchronous changes, undo, mirror to SceneMirror (interface)
src/operations/operation.hpp  Operation, Outcome and their structs
src/operations/scene_operations.*  queue, execution, loading
src/assistant/commands.*      text -> Operation
src/assistant/replies.*       Outcome -> Reply (text and tables)
src/assistant/command_chat.*  connects the chat and the operations
src/render/renderer.hpp       addMesh, removeMesh, addInstances, removeInstance, setPlacement
src/render/vulkan_common/scene_accel.*  one BLAS per mesh, one TLAS entry per instance
src/render/hiprt/hiprt_renderer.cpp     the same with HIPRT
src/app/                      SceneMirror for the active renderer, catalog folders, scripted commands
src/ui/assistant_panel.*      replies and tables in the history
assets/                       the user's models (README.md in git, everything else ignored)
```

```text
chat text -> commands -> SceneOperations -> SceneEditor -> Scene
                              |                  |-> SceneMirror -> Renderer (active backend)
                              |                  '-> undo history
                              '-> ModelCatalog, model loading (worker thread)
```

The order inside an edit is: check, change the renderer, change the scene, record undo. A renderer
that fails leaves the scene as it was. After an edit that changes the picture the application calls
`RenderPause::invalidate()`.

## Scripted checks

`RTX_VIEWER_COMMANDS="<command>;<command>"` runs commands through the chat after the models of the
command line are loaded, one per frame, and logs the answers. Switch tests and the frame dump come
after them. Every edit is logged with the time it took in the renderer.

## Constitution Check

| Principle | Result |
|-----------|--------|
| I (toolchain, errors) | PASS. Every failure is a `std::expected` error shown in the chat. |
| II (isolation) | PASS. The interface functions use project types; all three backends implement them alike. |
| III (decoupling) | PASS. The viewport and both frame contracts are unchanged. |
| IV (performance) | PASS. Edits happen outside the measured dispatch. The top level is built with the same flags as before, so trace times stay comparable. |
| V (scene model) | PASS with amendment 2.2.0 (operations asked for in the Assistant instead of a gizmo and numeric fields) and 2.3.0 (meshes and instances). |
| VII (dependencies) | PASS. None added. |
| VIII (unit tests) | PASS. Operations, undo, parsing, replies and model lookup are tested without a GPU. |
| IX (assistant) | PASS with amendment 2.2.0. Commands need no model and no microphone. |
| Platforms | PASS. No platform-specific code. Linux is not tested on this machine. |

No deviations.
