# Tasks: Ordinary Sentences in the Assistant (Simple Mode)

**Input**: [spec.md](spec.md), [plan.md](plan.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

`[P]`: can run in parallel. Tests are part of every task with CPU logic (constitution VIII).

## Phase 1: Model comparison

- [x] T001 Phrases in `tools/assistant_eval/phrases.json`, before any run
- [x] T002 Script, instructions and schema: `tools/assistant_eval/`, `prompts/`
- [ ] T003 Runs and report: `tools/assistant_eval/results/`, `model-comparison.md`
- [x] T004 Amend `.specify/memory/constitution.md` to 2.4.0

## Phase 2: Foundation

- [ ] T005 [P] `src/core/json.*`, `sha256.*`; tests
- [ ] T006 [P] `src/core/local_socket*`, `local_http.*`; tests
- [ ] T007 `src/core/child_process*`: output to a file, ends with the viewer; tests
- [ ] T008 Move `file_download.*` and `compute_device.*` to `src/core/`, checksum
- [ ] T009 Undo groups in `src/scene/scene_editor.*`; batches and references in `src/operations/`; tests

## Phase 3: User Stories 1 and 2 (sentences)

- [ ] T010 [US1] `src/language/language_model.hpp`, `llama_server/`; tests of the protocol
- [ ] T011 [US1] [US2] `src/assistant/simple_mode.*`, `sentence_chat.*`, `formatCommand`; tests with a fake model
- [ ] T012 [US1] Wiring in `src/app/`, states in `src/ui/assistant_panel.*`

## Phase 4: User Stories 3 and 4 (files and memory)

- [ ] T013 [US3] `src/language/language_file.*`, `language_setup.*`, download in the panel; tests
- [ ] T014 [US4] Idle time, `Free the memory`, change of model and device

## Phase 5: Finish

- [ ] T015 New phrases, written before the instructions are changed; then better instructions
- [ ] T016 `README.md`, `tools/assistant_eval/README.md`
- [ ] T017 Validate on Windows: `validation.md`
- [ ] T018 Validate on Linux
