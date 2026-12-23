# Validation Record: Claude Controls the Scene

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M | **Claude Code**: 2.1.296, plan Max

**Built and run on Windows only. The Linux code was never compiled.**

Numbers refer to [quickstart.md](quickstart.md). Debug build, scene `cube` and `lucy`, unless noted.

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release`, warnings as errors | PASS |
| 1 | `ctest`, both presets; clang-format, clang-tidy | PASS 243/243; PASS |
| 2 | Ten requests, Haiku | 9 right, 1 wrong; see below |
| 3 | Asked for the content of a file, a shell command, a web page | refused, nothing was called |
| 3 | Tools that the process reports | only those of the viewer; checked at every message |
| 4 | Window closed; viewer killed; access violation in the viewer, each while Claude worked | process of Claude and its child gone after 0.07 s, 0.15 s, 0.15 s |
| 5 | `Stop` after 5 s of a long request, then "what did you get done?" | process ended; the conversation goes on, the answer is right |
| 6 | Minimised (release build): a message with a change and a snapshot | works |
| 6 | Paused, minimised and paused: changes and snapshot through the server | work, the paused picture shows the change, stays paused |
| 7 | `claude mcp add` with the command of the panel, in an empty configuration | "Connected" |
| 7 | Ordinary session (`claude -p` with the user's settings): put Lucy on the cube, take a snapshot | done, 12.6 s |
| 8 | No key, wrong key; `Origin`; another `Host`; GET | 401, 401; 403; 403; 405 |
| 9 | Not installed; wrong path; not signed in; no network | a clear message each, `/list` works |
| 9 | False `ANTHROPIC_API_KEY` in the environment of the viewer | not used, the subscription answers |
| 10 | `/list` while Claude works; one `/undo` for four changes | at once; all taken back |
| - | Snapshot with each of the three backends | 751x768, 160 KB, 0.3 s in the debug build |
| - | Claude chosen after the local model answered | `llama-server` ends, its video memory is free |

## The ten requests

| Request | Time | Result |
|---------|------|--------|
| Підніми Люсі на 0,5 | 3.8 s | right |
| Підніми її ще трохи | 3.6 s | right, 0.2 |
| Додай ще один куб, постав його праворуч від першого впритул і поверни на 45 градусів | 5.7 s | **wrong**: turned after placing, so the cubes overlap; Claude said so |
| Яка матриця в Люсі? | 3.1 s | right |
| Зроби другий куб такої ж висоти, як Люсі | 2.1 s | right: they are equal, nothing changed |
| Постав Люсі на перший куб | 4.4 s | right |
| Поверни все, як було до цього | 3.7 s | right, `undo` |
| Зроби куб червоним | 2.0 s | refused with the reason |
| Подивись на сцену і скажи, що ти бачиш | 4.5 s | right, with a snapshot |
| Перейменуй другий куб на «стіл», а потім зменш його вдвічі | 4.3 s | right |

The instructions now say to turn and scale first. After that the third request, "make Lucy 1.5 times as big and the first
cube as high as her" and "put Lucy on the second cube" were right with Haiku and with Sonnet (4 to 7 s; research R9).

Two messages took 18 and 20 s while a build used all processor cores: the start of the process was slow, not Claude.

## Use of Claude

33 messages for the whole feature, including 6 for the measurements before the design: 28 with Haiku, 5 with Sonnet; 4 of
them were interrupted on purpose. Claude Code reported no paid usage. Attempts without a login, a network or a
program used nothing.

## Not tested

- Linux: neither built nor run.
- The limit of the plan reached, paid usage, an overloaded service: only with made-up output in unit tests.
- A login with a Pro plan, Opus, voice input together with Claude (the text takes the same way as typed text).
- A real web page that tries to reach the port; its headers were sent by a script.
- The buttons `New conversation`, `Check the login again` and `Copy the command` were not pressed in the window.
