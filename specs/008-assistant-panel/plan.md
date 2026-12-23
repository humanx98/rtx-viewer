# Implementation Plan: Assistant Panel with Voice Input

**Branch**: `008-assistant-panel` | **Date**: 2026-12-23 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/008-assistant-panel/spec.md`

## Summary

A dockable Assistant panel with a chat history and an input field. Holding a button records the
microphone through miniaudio; the clip is recognised by whisper.cpp on a worker thread, on the GPU
through its Vulkan backend or on the CPU, and the text is added to the input field. The model is
downloaded on request with the system's `curl`. The logic (draft, history, vocabulary, model list,
recording rules, order of events) is plain CPU code behind two interfaces, `VoiceRecorder` and
`Transcriber`, and is tested with fakes. Details: [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23; MSVC 19.50+ on Windows, GCC 14+ / Clang 18+ on Linux

**Primary Dependencies**: new submodules whisper.cpp 1.9.6 and miniaudio 0.11.26; Dear ImGui (its
`imgui_stdlib` helper and its Roboto font); `curl` at run time for the download only

**Storage**: `models/` (not in git), `config/voice_terms.txt`; nothing else is written

**Testing**: Catch2 for the CPU logic; scripted recognition of audio files through
`RTX_VIEWER_VOICE_TEST`; the live microphone by hand

**Target Platform**: Windows 11 x64 and Linux x64

**Project Type**: desktop application (existing CMake project)

**Performance Goals**: SC-002: under 2 s for a phrase of 5-10 s on the RX 6800M; SC-003: no frame above
250 ms

**Constraints**: nothing blocks the UI thread; no speech resource before the first use; offline except
for the download

**Scale/Scope**: 1 panel, 2 interfaces with one implementation each, 5 known models

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.* (Constitution 2.1.0)

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | Project code with the usual flags; third-party code without warnings. Failures are `std::expected` or events and shown in the panel. |
| II. Backend Isolation | PASS | Renderers are not touched. |
| III. Renderer / Viewport Decoupling | PASS | The second `VkInstance` is the allowed exception: inside ggml's shared library, created on first voice use. |
| IV. Measurable Performance | PASS | Measurement is not changed. The panel shows when recognition is active; the README says not to compare backends meanwhile. |
| V. Normalized Scene Model | PASS | Not touched. |
| VI. Device Policy | PASS | Applies to renderers; speech devices follow Principle IX. |
| VII. Dependency Discipline | PASS | Only approved submodules, font and tools; the SPIR-V headers are checked at configure time. |
| VIII. CPU-Logic Unit Testing | PASS | Tests for all logic listed there, with fake recorder and transcriber. |
| IX. Assistant and Local Speech | PASS | Local, in memory only, push-to-talk, worker threads, isolation check extended. |
| Platforms, layout | PASS | One source file per platform for the child process; the rest is shared. |

**Post-design re-check**: PASS, no violations.

## Project Structure

### Documentation (this feature)

```text
specs/008-assistant-panel/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md, tasks.md
├── contracts/speech.md, contracts/ui.md
├── checklists/requirements.md
└── validation.md        # written during implementation
```

### Source Code (repository root)

```text
config/voice_terms.txt                 # NEW: the user's vocabulary
models/                                # NEW, ignored by git
cmake/FindVulkanTools.cmake, ThirdParty.cmake
third_party/whisper.cpp, miniaudio     # NEW submodules
src/
├── core/child_process.hpp, child_process_{linux,windows}.cpp   # NEW
├── speech/                            # NEW: plain interfaces and CPU logic (rtx_speech)
│   ├── audio_clip.*, vocabulary.*, speech_model.*, model_download.*
│   ├── speech_device.*, transcriber.hpp, voice_recorder.hpp
│   ├── whisper/whisper_transcriber.*  # rtx_speech_whisper
│   └── miniaudio/microphone.*         # rtx_speech_miniaudio
├── assistant/draft.*, assistant.*     # NEW: draft, history, controller (rtx_assistant)
├── ui/assistant_panel.*               # NEW; main_window.* docks it
├── viewport/vulkan/vulkan_viewport.cpp   # font
└── app/application.*, assistant_setup.*  # wiring, environment variables
tests/unit/                            # new cases; tests/isolation_check.cmake
```

**Structure Decision**: `assistant` knows only the interfaces in `speech`, so it can be tested without
a microphone or a model, and a language model can later be added next to it without touching speech.

## Complexity Tracking

No violations.
