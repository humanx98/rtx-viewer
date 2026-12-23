# Validation Record: Assistant Panel with Voice Input

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, 8-core CPU, AMD Radeon RX 6800M + AMD
Radeon(TM) Graphics, MSVC 19.51, Vulkan SDK 1.4.370.0, whisper.cpp 1.9.6, miniaudio 0.11.26, model
`large-v3-turbo-q5_0`

**Run on Windows only. Nothing in this feature was built or run on Linux.** Nobody has spoken into
the microphone yet: speech came from audio files, the microphone recorded only silence. Numbers refer
to [quickstart.md](quickstart.md).

## Checks on Windows

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release` | PASS, no warnings from project code |
| 2 | `ctest` | PASS 112/112 in both presets |
| 3 | `format-check`, clang-tidy with the arguments of the `tidy` target, files in parallel | PASS |
| 4 | Default layout | PASS, Assistant is a column between Viewport and Stats |
| 5 | Ukrainian letters and `wasd` typed, `W` held over the Viewport, `Enter`, `Send` | PASS, camera unchanged; it moves when the field is not active |
| 6 | Missing characters | PASS in the panels looked at (default layout, Voice settings) |
| 7 | Ukrainian and English files on the RX 6800M | PASS, see below |
| 8 | The same on the CPU and the integrated GPU | PASS, see below |
| 9 | Frame rate | see below |
| 10 | Video memory | 199 MB before voice use, 1130 MB with the model loaded (+931 MB) |
| 11 | Vocabulary | small effect, see below |
| 12 | No model in the folder | PASS: button disabled with a reason, Download offered, chat works |
| 13 | No network, cancel, continue, finish | PASS; the file continued from a part has the expected SHA-256 |
| 14 | Damaged model: wrong header, cut file | PASS, error in the panel, viewer keeps running |
| 15 | Close while recognising | PASS, exit code 0: 0.4 s on the RX 6800M; on the CPU the window disappears at once and the process ends after about 7 s |
| 15 | Close while downloading | tested with the download class only, not in the window: `curl` is ended |
| - | Text added while the field is active, two phrases in a row | PASS |
| - | Microphone: hold, short press, silence, focus loss while holding, `Space` | PASS (window messages, not a real mouse) |
| - | Debug build with the validation layer during recognition | PASS, no message |

Further not run: fallback from a GPU that cannot load the model to the CPU, unplugging the microphone,
a phrase of 2 minutes, a vocabulary over 223 tokens (the last two only in unit tests with fakes).

### Recognition time

Release build, time per phrase without loading the model (0.6-0.9 s, once).

| Recording | RX 6800M, vsync on | RX 6800M, vsync off | Integrated GPU | CPU |
|-----------|--------------------|---------------------|----------------|-----|
| Ukrainian 6.3 s (first phrase) | 0.79 s | 0.94 s | 8.66 s | 11.64 s |
| Ukrainian 7.3 s | 0.73 s | 1.26 s | 6.23 s | 11.33 s |
| Ukrainian 9.7 s | 0.90 s | 1.14 s | 6.25 s | 11.88 s |
| Ukrainian 20.4 s | 1.14 s | 1.50 s | not run | not run |
| English 11.0 s | 0.72 s | 1.36 s | 5.98 s | 11.32 s |

One run each. The very first phrase on a machine took 3.4 s, because the driver compiles the
shaders; it keeps them for later starts. The first vsync-off value is from a later run without a
vocabulary.

### Text

FLEURS recordings (uk_ua) against their reference texts:

| Reference | Recognised (RX 6800M) |
|-----------|-----------------------|
| Щойно ви виберетеся з течії, плисти назад буде не складніше, ніж зазвичай. | Щойно ви виберетеся з **дичії**, **плести** назад буде не складніше, ніж зазвичай. |
| Мені здалося, що це не має сенсу, це безперечно було нечесно. | Мені **здається**, що це не має сенсу. Це безперечно було нечесно. |
| Учені стверджують, що оперення цієї тварини було каштаново-коричневим зверху з нижньою частиною блідого або каротиноїдного кольору. | Учені стверджують, що **операння** цієї тварини було каштаново-**коричним** зверху, з нижньою частиною **блюдового** або каротиноїдного кольору. |

The CPU and the integrated GPU give the same text except for single letters. English (`jfk.wav`) had
no error, also with the language set to Ukrainian. Automatic detection chose the right language for
one file of each language.

Vocabulary: with a synthetic English voice `swapchain` was written as one word with the vocabulary and
as `swap chain` without it; `HIPRT` and `BVH` were right in both cases, `Vulkan` was wrong in both. The
effect on Ukrainian speech with such terms was not measured.

### Frame rate during recognition

Cube, Vulkan RT, release build.

| | Frame rate idle | Frame rate during recognition | Longest frame |
|---|-----------------|-------------------------------|---------------|
| RX 6800M, vsync on | 99 | 98-99 | 13 ms; 24 ms once, while the model was loaded |
| RX 6800M, vsync off | 1028 | 870-948 | 9 ms; 25 ms once, while the model was loaded |
| Integrated GPU, vsync off | 1029 | 916-964 | 16 ms; 62 ms once, while the model was loaded |
| CPU, vsync off | 1009 | 840-852 | 7 ms |

The trace time shown in the Stats panel rises from 0.06 ms to up to 0.16 ms while the same GPU
recognises speech, so backends must not be compared at that moment.

Success criteria: SC-002 and SC-003 are met in these runs. For SC-004 there is no direct comparison with
the version before the feature; no speech library is started and no model is loaded before voice use.

## Problems found by these runs

- ggml was built for AVX-512 on a CPU without it and crashed: research R1.
- An almost silent recording became an invented sentence: research R6. The check now needs 0.2 s of
  sound clearly above the background. Loud even noise (about -34 dB) still passes and can become a word
  such as "Дякую."; quiet speech in strong noise is rejected.
- The buttons moved while recording, because the status was shown below them. It is now above the
  input field.
- The window stayed for several seconds when it was closed during recognition on the CPU: research R6.

- The owner saw Russian letters in dictated text. Reproduced with a vocabulary of Russian sentences:
  `выберетеся` in the first Ukrainian file, with the language set to Ukrainian and to detection. After
  the change of research R10 the five test files have no Russian letter with either setting, the word is
  `виберетеся`, and the recognition time is the same. `ctest` 113/113 in both presets. Not tested with
  Russian speech or with the owner's voice.

## Open

- Live microphone, M1-M5 (T023).
- Linux, L1-L4 (T024).
