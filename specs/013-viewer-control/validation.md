# Validation Record: The Whole Viewer Through the Chat

**Date**: 2026-12-24 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M and integrated AMD Radeon Graphics

**Built and run on Windows only. The Linux code was never compiled.**

Numbers refer to [quickstart.md](quickstart.md). Debug build with the validation layer unless noted.

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release`; `ctest`; clang-format, clang-tidy | no warnings; PASS |
| 2 | Every command, with `/undo` | as in the contract |
| 3 | Claude: hide, view from above, VSync off in one message; one `/undo` | all three back |
| 4 | Backend RT → RQ, RT → HIPRT, RT → RQ → HIPRT → RT, viewport GPU integrated, HIPRT with the integrated viewport GPU; each undone; running and paused | no validation message |
| 4 | Paused: camera, hide, show, backend, viewport GPU | the picture is traced again, it stays paused |
| 5 | HIPRT with two frames in flight; semaphore off, buffer off, each undone | the same levels as before |
| 6 | Drags and `W` with messages sent to the window, then `/undo` | one step, camera as before |
| 7 | Hide, switch to HIPRT, show; hide with ray query; back | same pixels as never hidden |
| 8 | Clear and undo; the same with a missing file | same pixels; the file is named, nothing changes, works when it is back |
| 9 | Snapshots: no name, twice the same Ukrainian name, `../x`, `C:/x`, `CON`; minimised | saved, `_2`, refused three times, saved |
| 10 | Frame an object 0.02, 1000 and 2 units wide, the last 10000 units away, also from above | inside the picture, 5 to 11 % away from the left and right borders |
| - | Minimised: backend and undo; viewport GPU | work; refused with the reason |
| 12 | All phrases through the viewer (release) | see [phrases.md](phrases.md) |
| 13 | Claude, release build | below |

## Claude (Haiku), four messages

| Message | Time | Result |
|---------|------|--------|
| Сховай куб, подивись зверху і вимкни vsync | 3.3 s | right |
| Який зараз бекенд і де стоїть камера? Перемкни рендерер на HIPRT. | 5.9 s | right |
| Покажи Люсі повністю спереду і збережи знімок під назвою люсі | 4.5 s | right |
| Збережи знімок у файл C:/temp/x.png, а потім очисти сцену | 4.5 s | cleared; the file was refused and Claude said so |

## Not tested

- Linux: nothing was compiled or run.
- Clicks in the Stats panel and on `Send speech at once` with a real mouse. The checkbox is shown, off. What a click does to history
  and speech is covered by unit tests with a fake viewer, recorder and transcriber.
- `Send speech at once` with a microphone, and losing the focus while recording.
- `File → Open OBJ…` and its undo in the window.
- A backend or GPU that really fails when undo wants it back: only with a fake viewer.
- A display that offers no mode without VSync: only with a fake viewer.
