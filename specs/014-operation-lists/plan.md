# Implementation Plan: Many Operations in One Call

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Date**: 2026-12-25

## Summary

`SceneOperations` runs a list of the existing operations on the scene without the renderer and passes the difference on once. The MCP
server gets the tool `run_list`, whose entries become ordinary calls. The panel starts with Claude. No new dependency.

## Structure

```text
src/scene/scene_editor.*      begin, commit and roll back several changes; instances passed on together
src/render/renderer.hpp       + setInstances (all backends)
src/operations/scene_operations.*  + submitList; undo of a group passed on together
src/mcp/scene_tools.*         + run_list: entries -> calls -> operations; one answer
src/mcp/external_access.*     + reading without changing
src/assistant/                a list in the chat; Claude at the start
src/ui/, src/app/             two switches; environment variables
prompts/scene_tools.txt       when to use lists
```

```text
run_list -> SceneTools -> SceneOperations -> SceneEditor -> (end) RendererMirror -> Renderer::setInstances
                                   '-> Viewer: camera, settings
```

## Constitution Check

| Principle | Result |
|-----------|--------|
| I (toolchain, errors) | PASS. Failures are `std::expected` and name the entry. |
| II (isolation) | PASS. `setInstances` has only project types; every backend has it. |
| III (decoupling) | PASS. Not touched. |
| IV (performance) | PASS. Builds stay outside the measurement. |
| V (scene model) | PASS. Everything goes through the operations; one history. |
| VII (dependencies) | PASS. None added. |
| VIII (unit tests) | PASS. No GPU, no Claude. |
| IX (assistant) | PASS with amendment 2.7.0: Claude is selected at the start. |
| X (Claude, MCP) | PASS with amendment 2.7.0: reading without changing; a long list is shown shortened. |
| Platforms | PASS. No platform code. Linux is not tested here. |

No deviations.
