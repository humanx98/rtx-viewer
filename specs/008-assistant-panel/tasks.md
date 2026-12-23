---

description: "Task list for feature 008: Assistant Panel with Voice Input"
---

# Tasks: Assistant Panel with Voice Input

**Input**: Design documents from `specs/008-assistant-panel/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included for CPU logic (constitution VIII).

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)

## Phase 1: Setup

- [x] T001 Amend `.specify/memory/constitution.md` to 2.1.0
- [x] T002 Add submodules `third_party/whisper.cpp` (v1.9.6) and `third_party/miniaudio` (0.11.26)
- [x] T003 Build both in `third_party/CMakeLists.txt`; checks in `cmake/ThirdParty.cmake` and `cmake/FindVulkanTools.cmake`; `/models/` in `.gitignore`

## Phase 2: Foundational

- [x] T004 [P] `src/core/child_process.hpp` with one source file per platform, and tests
- [x] T005 [P] Extend `tests/isolation_check.cmake` to `src/speech/*.hpp` and `src/assistant/*.hpp` and to whisper, ggml and miniaudio types

## Phase 3: User Story 1 - Write in the Assistant panel (P1)

**Independent test**: quickstart checks 4-6.

- [x] T006 [P] [US1] Tests for draft and history in `tests/unit/assistant_tests.cpp`
- [x] T007 [US1] `src/assistant/draft.*`, chat part of `src/assistant/assistant.*`
- [x] T008 [US1] Font with Ukrainian letters in `src/viewport/vulkan/vulkan_viewport.cpp`
- [x] T009 [US1] `src/ui/assistant_panel.*`; column in the default layout in `src/ui/main_window.cpp`

## Phase 4: User Story 2 - Dictate a message (P1)

**Independent test**: quickstart checks 7-11 and M1-M5.

- [x] T010 [P] [US2] Tests for clips, vocabulary and the controller with fakes in `tests/unit/`
- [x] T011 [US2] `src/speech/audio_clip.*`, `vocabulary.*`, `transcriber.hpp`, `voice_recorder.hpp`; `config/voice_terms.txt`
- [x] T012 [US2] `src/speech/miniaudio/microphone.*`
- [x] T013 [US2] `src/speech/whisper/whisper_transcriber.*`
- [x] T014 [US2] Voice part of `src/assistant/assistant.*` and of the panel
- [x] T015 [US2] Wiring and environment variables in `src/app/`

## Phase 5: User Story 3 - Get and change the model (P2)

**Independent test**: quickstart checks 12-14.

- [x] T016 [P] [US3] Tests for the model list and the download arguments in `tests/unit/speech_tests.cpp`
- [x] T017 [US3] `src/speech/speech_model.*`, `src/speech/model_download.*`; download controls in the panel

## Phase 6: User Story 4 - Choose device and language (P2)

**Independent test**: quickstart checks 8, 9 and 11.

- [x] T018 [P] [US4] Tests for the device list and its matching in `tests/unit/speech_tests.cpp`
- [x] T019 [US4] `src/speech/speech_device.*`; device, language and fallback in transcriber and panel

## Phase 7: Polish

- [x] T020 `README.md`: panel, model, vocabulary, environment variables, prerequisites
- [x] T021 Build of both presets, `ctest`, `format-check`, `tidy`
- [x] T022 Run the checks of quickstart.md on Windows; write `validation.md`
- [ ] T023 Live microphone by the owner (M1-M5)
- [ ] T024 Linux checks by the owner (L1-L4)

## Dependencies

Phases 1 → 2 → 3 → 4 → (5, 6) → 7. The minimum useful result is Phase 3: a chat panel that displays
Ukrainian text. Phase 4 needs a model file, which can be put in `models/` by hand before Phase 5.
