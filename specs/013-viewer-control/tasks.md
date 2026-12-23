# Tasks: The Whole Viewer Through the Chat

**Input**: [spec.md](spec.md), [plan.md](plan.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/](contracts/), [quickstart.md](quickstart.md)

`[P]`: can run in parallel. Tests are part of every task with CPU logic (constitution VIII).

## Phase 1: Foundation

- [x] T001 Amend `.specify/memory/constitution.md` to 2.6.0
- [ ] T002 Repeat the old phrase sets with the unchanged instructions; write the new phrases (`tools/assistant_eval/`)
- [ ] T003 [P] Camera math in `src/scene/camera.*`
- [ ] T004 [P] `src/operations/settings.*`: values, choices, reasons
- [ ] T005 [P] `src/operations/snapshot_file.*`
- [ ] T006 `src/scene/scene*`: visibility, clear, steps of others, depth in steps

## Phase 2: User Stories 1 to 5

- [ ] T007 [US1] Operations and undo across all in `src/operations/`, `viewer.hpp`, tests with a fake viewer
- [ ] T008 [US1] [US2] [US3] `src/app/viewer_port.cpp`; clicks and mouse movements become steps; minimised window
- [ ] T009 [US2] `Viewport`: whether VSync can be off
- [ ] T010 [US2] [US3] [US4] [US5] Commands and answers in `src/assistant/`
- [ ] T011 [US2] [US3] [US4] [US5] MCP tools and instructions in `src/mcp/`, `prompts/`
- [ ] T012 [US2] [US3] [US4] [US5] Schema, instructions and reading for the local model; phrases until SC-001 and SC-002

## Phase 3: User Story 6

- [ ] T013 [US6] Speech at once in `src/assistant/assistant.*`, `src/ui/assistant_panel.*`

## Phase 4: Finish

- [ ] T014 `README.md`
- [ ] T015 Validate on Windows: `validation.md`
- [ ] T016 Validate on Linux
