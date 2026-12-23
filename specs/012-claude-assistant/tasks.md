# Tasks: Claude Controls the Scene

**Input**: [spec.md](spec.md), [plan.md](plan.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/](contracts/), [quickstart.md](quickstart.md)

`[P]`: can run in parallel. Tests are part of every task with CPU logic (constitution VIII).

## Phase 1: Foundation

- [x] T001 Amend `.specify/memory/constitution.md` to 2.5.0
- [x] T002 Measure `claude -p`: tools, latency, errors (research R2, R3, R10)
- [ ] T003 [P] `src/core/json.*` writing, `png.*`, `base64.hpp`, `random_key.hpp`, `output_file.hpp`; tests
- [ ] T004 [P] `src/core/child_process*`: environment, working directory, input, output; `findProgram`; tests
- [ ] T005 [P] `src/core/local_socket*` listening, `local_http.*` server side; tests
- [ ] T006 [P] Undo groups named by the caller in `src/scene/scene_editor.*`, `src/operations/`; tests

## Phase 2: User Stories 1 and 2

- [ ] T007 [US1] [US2] `src/mcp/protocol.*`, `server.*`; tests
- [ ] T008 [US1] `src/mcp/scene_tools.*`, `prompts/scene_tools.txt`; tests
- [ ] T009 [US1] [US2] [US3] `src/claude/protocol.*`, `claude_code.*`, `prompts/claude.txt`; tests
- [ ] T010 [US1] `src/assistant/claude_chat.*`; tests with a fake process
- [ ] T011 [US1] [US3] Wiring and snapshot in `src/app/`, choice and states in `src/ui/assistant_panel.*`

## Phase 3: User Story 4

- [ ] T012 [US4] Second server, switch, key file and command in the panel

## Phase 4: Finish

- [ ] T013 `README.md`
- [ ] T014 Validate on Windows: `validation.md`
- [ ] T015 Validate on Linux
