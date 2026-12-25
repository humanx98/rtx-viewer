# Tasks: Viewer UI with a Floating Panel

**Input**: [spec.md](spec.md), [plan.md](plan.md), [research.md](research.md), [data-model.md](data-model.md),
[contracts/](contracts/), [quickstart.md](quickstart.md)

`[P]`: can run in parallel. Tests are part of every task with CPU logic (constitution VIII).

## Phase 1: Foundation

- [x] T001 Amend `.specify/memory/constitution.md` to 2.8.0
- [x] T002 [P] Shift of the picture in `src/scene/camera.*`, `src/render/renderer.hpp` (removed again, T015)
- [x] T003 [P] Newest change and undo of one certain change in `src/scene/scene_editor.*`, `src/operations/`
- [x] T004 [P] Scaling and window size in `src/viewport/`
- [x] T005 [US4] Theme and widgets in `src/ui/imgui/`

## Phase 2: User stories

- [x] T006 [US1] Changes, turns and marks in `src/assistant/`
- [x] T007 [US1] [US3] Layout, messages and folding in `src/ui/`
- [x] T008 [US1] Chat in `src/ui/imgui/chat_panel.*`
- [x] T009 [US2] Controls and `Voice and Claude` in `src/ui/imgui/`
- [x] T010 [US1] [US2] [US3] Main window and wiring in `src/ui/imgui/main_window.*`, `src/app/`

## Phase 3: Finish

- [x] T011 [US4] Screenshots at all scalings, looked at and corrected
- [x] T012 `README.md`
- [x] T013 Validate on Windows: `validation.md`
- [x] T015 [US3] The panel changes nothing in the picture: remove the shift
- [ ] T014 Validate on Linux
