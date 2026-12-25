# Tasks: Many Operations in One Call

**Input**: [spec.md](spec.md), [plan.md](plan.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/](contracts/), [quickstart.md](quickstart.md)

`[P]`: can run in parallel. Tests are part of every task with CPU logic (constitution VIII).

## Phase 1: Foundation

- [x] T001 Amend `.specify/memory/constitution.md` to 2.7.0
- [x] T002 [P] `setInstances` in `src/render/` for all backends and in `src/app/scene_setup.*`
- [x] T003 Begin, commit, roll back in `src/scene/scene_editor.*`

## Phase 2: User Stories 1 to 3

- [x] T004 [US1] [US2] `submitList` in `src/operations/`; undo of a group passed on together
- [x] T005 [US1] [US2] [US3] `run_list` in `src/mcp/scene_tools.*`
- [x] T006 [US1] Lists in the chat: `src/assistant/claude_chat.*`, `replies.*`
- [x] T007 [US1] `prompts/scene_tools.txt`

## Phase 3: User Stories 4 and 5

- [x] T008 [US4] Reading without changing: `src/mcp/external_access.*`, `src/ui/`, `src/app/`
- [x] T009 [US5] Claude at the start: `src/assistant/responder.hpp`, `src/app/assistant_setup.*`, `tools/assistant_eval/`

## Phase 4: Finish

- [x] T010 `README.md`
- [x] T011 Validate on Windows: `validation.md`
- [ ] T012 Validate on Linux
