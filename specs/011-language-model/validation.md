# Validation Record: Ordinary Sentences in the Assistant

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M, integrated AMD GPU

**Built and run on Windows only. The Linux code was never compiled.**

Numbers refer to [quickstart.md](quickstart.md). Release build unless noted.

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release`, warnings as errors | PASS |
| 2 | `ctest`, both presets; clang-format, clang-tidy | PASS 212/212; PASS |
| 3 | `final` in the viewer, new sentences, once | 40 of 45, 1 refused, 4 wrong, no wrong delete |
| 3 | `test` in the viewer | 49 of 50, 1 wrong, no wrong delete (sentences known, see model-comparison.md) |
| 3 | `holdout`; `dev`, also in the debug build | 39 of 42; 11 of 12; no wrong delete |
| 4 | Window closed; access violation in the viewer; viewer killed; killed while loading | no `llama-server` 1 to 2 s later |
| 5 | Server killed; server suspended | error, the next sentence starts a new one; the suspended one is ended after 60 s |
| 6 | Model file with random content; no program and no model | clear message; download offered, `/` commands work |
| 7 | Two viewers at the same time | both answer, two servers |
| 8 | Idle time of 4 s; `Free the memory` | process ends |
| 9 | Paused, two sentences | carried out, 2 frames traced, stays paused |
| 10 | GPU hidden from the server | CPU with a message, first sentence 22 s |
| 10 | Two 12B models, 15 GB on the 12 GB card | **no error**: Windows moves memory to RAM, answers take 9 to 21 s |
| 11 | Trace time and frame rate | see below |
| 12 | 601 instances, not more | works; "delete the cube" is answered with the list of cubes |
| 13 | Download, check and unpacking of llama.cpp from the network (hidden test `[download]`) | PASS |
| - | `Stop` while loading | nothing changed, the next sentence works |

## Time and memory

| | |
|-|-|
| Time for a sentence, model loaded | median 0.9 to 1.0 s, longest 4.7 s |
| Loading, then the first sentence | 4 to 7 s, then 2.6 s more |
| Video memory | 3.1 GB |

Without VSync, RT pipeline, `lucy`, median of the logged values:

| | Trace time | Frames per second | Longest frame |
|-|------------|-------------------|---------------|
| Before the first sentence, incl. loading | 0.10 ms | 972 | 3.7 ms |
| 12 sentences without a break | 0.20 ms | 846 | 42 ms |
| Model loaded, nothing to do | 0.12 ms | 952 | 2.3 ms |

## Success criteria

SC-001 met (89 % of new sentences, no wrong delete), SC-002 met, SC-003 met, SC-004 met, SC-005 by design: no
process exists then; the memory of the viewer itself was not compared.

## Open

- Linux (T018): nothing was compiled or run, including the end of the process with the viewer.
- The model was not downloaded with the button; the button uses the code of check 13, and the model came from the
  same address with `curl`.
- The memory error of the server that leads to the CPU: only its text is tested, it did not happen here.
- Port taken between the choice and the start: only the message is tested.
- Thousands of instances: 601 was the most.
- Sentences spoken into the microphone.
- After the viewer is killed or crashes, the log of `llama-server` (a few KB) stays in the temporary folder.
- A minimised window: the operations of an answer wait until the window is restored.
