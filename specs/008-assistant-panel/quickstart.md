# Quickstart & Validation: Assistant Panel with Voice Input

## Checks on Windows

`$env:RTX_VIEWER_VOICE_TEST` feeds audio files instead of the microphone (contracts/ui.md).

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release` | no warnings from project code |
| 2 | `ctest` for both presets | all pass |
| 3 | `format-check`, `tidy` | pass |
| 4 | Start the viewer | Assistant is a column next to Stats |
| 5 | Type `ґ є і ї ’` and `wasd` with the pointer over the Viewport, `Enter` | text in the history, camera unchanged |
| 6 | Look at all panels | no missing characters |
| 7 | Ukrainian and English recordings, GPU | text close to the reference, time logged |
| 8 | The same on the CPU and on the integrated GPU | same or similar text, time logged |
| 9 | `RTX_VIEWER_LOG_STATS=1` during check 7, vsync on and off | frame rate and longest frame |
| 10 | Video memory before voice use, with the model loaded | unchanged before; growth recorded |
| 11 | With and without the vocabulary | effect on terms recorded |
| 12 | Start with an empty model folder | button disabled, Download offered, chat works |
| 13 | Download, cancel, continue, no network | as in User Story 3 |
| 14 | A damaged model file | error in the panel, viewer keeps running |
| 15 | Close the viewer while recognising and downloading | ends promptly, no process left |

## Live microphone (by the owner)

| # | Step | Expected |
|---|------|----------|
| M1 | Hold `Hold to talk`, wait for `Recording`, say a sentence, release | text in the input field, not sent |
| M2 | Say another sentence | added after the first one |
| M3 | Correct a word, press `Enter` | message in the history with the times |
| M4 | Click the button shortly; hold it in silence; hold it and press `Alt+Tab` | hint; hint; phrase so far is recognised |
| M5 | Say a sentence with HIPRT, swapchain, viewport; edit `config/voice_terms.txt`; repeat | effect of the vocabulary |

## Checks on Linux (by the owner)

| # | Check | Expected |
|---|-------|----------|
| L1 | Configure and build with GCC and Clang (`spirv-headers` when the SDK is not used) | no warnings |
| L2 | `ctest`, `format-check`, `tidy` | pass |
| L3 | Checks 4-15 | as on Windows |
| L4 | M1-M5 with PipeWire or PulseAudio; download without `curl` installed | works; the panel names the missing tool |
