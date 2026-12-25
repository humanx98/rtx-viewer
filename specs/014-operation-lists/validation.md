# Validation Record: Many Operations in One Call

**Date**: 2026-12-25 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M and integrated AMD Radeon Graphics

**Built and run on Windows only. The Linux code was never compiled.**

Numbers refer to [quickstart.md](quickstart.md).

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release`; `ctest`; `format-check`; clang-tidy on `src` | no warnings; 291 of 291 in both; clean; clean |
| 2 | 400 entries (100 pairs), then `/undo`; debug, validation layer; Vulkan RT, ray query, HIPRT | one update of all instances for the list and one for the undo; the picture is the same as before; no validation message |
| 2 | 1000 entries, debug | 0.4 to 1.0 s on the CPU |
| 3 | Fifth entry fails after a move, a new view, VSync and a deleted mesh; each backend | reply names entry 5 and the reason; same picture |
| 4 | Models not loaded | read first, then one update |
| 5 | The same 400 changes with vsync off, release | see below |
| 6 | `RTX_VIEWER_MCP=read` | list of questions answered; mixed list and single change refused |
| 7 | 100 pairs through Claude | see below |
| 8 | Start without a message | no child process except the console, no open port; Claude is selected in the panel |
| 8 | `claude` missing; not signed in (empty configuration folder) | the message says what to do and names the local model; `/list` works |
| - | Phrases of the local model through the viewer | the same scores as in 013: 62/62, 74/74, 80/87, 42/45 |

## 100 pairs of `lucy` on `cube`, 10 x 10

Message: "Постав 100 пар: lucy стоїть на cube, сіткою 10 на 10, щоб пари не торкалися одна одної, і покажи всю сцену". Claude Haiku,
release build, one run.

| | |
|---|---|
| Tool calls | 4: the models, one pair with its sizes (4 entries), a check (2), all the rest (399) |
| Whole message | 30.5 s, of which about 23 s writing the long list |
| The viewer running the long list | 2.4 ms, and 1.3 ms for the renderer |
| Snapshot | looked at: 10 x 10, every Lucy stands on her cube, gaps between the pairs, all in the picture |
| One `/undo` | the scene is empty |

Before this feature the same took about 400 calls; that is an observation of the user, not repeated with Claude. Only the viewer's part was
measured, with a script instead of Claude: 400 single calls 2.7 s, one list 0.2 s including loading both models again.

Frame rate with this grid in full view, VSync off, release, viewport about 750 x 770:

| Backend | FPS | Trace time |
|---------|-----|------------|
| Vulkan RT pipeline | 880 to 890 | 0.13 ms |
| Vulkan ray query | 810 to 820 | 0.16 ms |
| HIPRT | 565 | 1.18 ms |

## Claude messages used: 4

| Message | Time | Result |
|---------|------|--------|
| hello (sent by mistake, in the check of a missing `claude`) | 2.6 s | answered |
| The 100 pairs | 30.5 s | right |
| Розстав 60 кубів по колу радіусом 20 і поверни кожен обличчям до центру | 30.5 s | two calls, 180 changes; one `/undo` cleared it. No picture was looked at |
| Додай 5 bunny в ряд, а потім скажи, де стоїть третій | 5.0 s | there is no such model here; Claude said so and named the others |

## Not tested

- Linux: nothing was compiled or run.
- A real Claude Code session in a terminal: its server was used by a script only.
- Clicks on the two switches for other sessions and on the model choice with a real mouse; the section of the switches was not looked at.
- A list with changes and questions written by Claude without being led to it, and Claude correcting a list that failed.
- **Stop** while a long list is being written.
