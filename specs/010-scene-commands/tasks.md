# Tasks: Scene Operations and Text Commands

**Input**: [spec.md](spec.md), [plan.md](plan.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

`[P]`: can run in parallel. Tests are part of every task with CPU logic (constitution VIII).

## Phase 1: Foundation

- [x] T001 Amend `.specify/memory/constitution.md` to 2.2.0
- [x] T002 [P] `src/scene/transform.*`: compose, split, box in the scene; `tests/unit/transform_tests.cpp`
- [x] T003 [P] `src/scene/names.*`: name rules; tests in `tests/unit/scene_editor_tests.cpp`
- [x] T004 `src/scene/scene.*`: insert, remove, replace, find; `tests/unit/scene_tests.cpp`
- [x] T005 `removeObject` and `setPlacement` in `src/render/renderer.hpp`
- [x] T006 [P] Both in `src/render/vulkan_common/` (RT pipeline and ray query)
- [x] T007 [P] Both in `src/render/hiprt/hiprt_renderer.cpp`

## Phase 2: User Story 1 (look and change) and User Story 2 (undo)

- [x] T008 [US1] [US2] `src/scene/scene_editor.*` with undo; `tests/unit/scene_editor_tests.cpp`
- [x] T009 [US1] `src/operations/`; `tests/unit/operations_tests.cpp`
- [x] T010 [US1] `src/assistant/commands.*`, `replies.*`, `command_chat.*`; `tests/unit/commands_tests.cpp`
- [x] T011 [US1] Replies in `src/assistant/assistant.*` and tables in `src/ui/assistant_panel.cpp`
- [x] T012 [US1] Wiring in `src/app/`: mirror, queue, pause, File > Open through the editor, `RTX_VIEWER_COMMANDS`

## Phase 3: User Story 3 (models by name)

- [x] T013 [US3] `src/scene/model_catalog.*`; `tests/unit/model_catalog_tests.cpp`
- [x] T014 [US3] `assets/README.md`, `.gitignore`, `RTX_VIEWER_ASSETS`, loading for `/add`

## Phase 4: Finish

- [x] T015 `README.md` with the command list
- [x] T016 Validate on Windows: `validation.md`
- [ ] T017 Validate on Linux

## Phase 5: Release deleted meshes (FR-030 to FR-033, requested on 2026-12-23)

- [x] T018 `src/scene/mesh_source.*`; source and fingerprint in `SceneObject`
- [x] T019 History without meshes, undo with a mesh loaded again: `src/scene/scene_editor.*`; tests
- [x] T020 Loading for undo in `src/operations/`, reply, wiring in `src/app/`; tests
- [x] T021 Measure memory and undo time, update `validation.md` and `README.md`

## Phase 6: Meshes and instances (FR-034 to FR-040, requested on 2026-12-23)

- [x] T022 Constitution 2.3.0; spec, plan, research, data model and contracts
- [x] T023 `src/scene/scene.*`, `scene_editor.*`: meshes and instances, undo; tests
- [x] T024 `src/render/renderer.hpp`, `vulkan_common/`, `hiprt/`: one geometry, many instances
- [x] T025 `src/operations/`, `src/assistant/`, `src/app/`: the split, hints, File > Open; tests
- [x] T026 Compare pictures, measure memory and time, update `validation.md` and `README.md`
