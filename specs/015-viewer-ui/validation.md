# Validation Record: Viewer UI with a Floating Panel

**Date**: 2026-12-25 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M and integrated AMD Radeon Graphics

**Built and run on Windows only. The Linux code was never compiled.**

Numbers refer to [quickstart.md](quickstart.md). "Mouse" is real mouse input sent by a tool to the release build.

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release`; `ctest`; clang-format on the changed files; clang-tidy on `src` | no warnings; 300 of 300 in both; clean; clean after corrections, the corrected files checked again |
| 2 | Screenshots, looked at | see [screenshots/](screenshots/); not every state at every scaling, see below |
| 2 | Long names | an instance name without spaces breaks in the answer, a table scrolls sideways, model names end in "..." |
| 3 | Mouse: `Chat` / `Controls`, minus, `Panel`, `Side`, `Clear`, `Undo`, `Snapshot`, `Pause`, renderer to HIPRT, shared buffer off, GPU list, `Voice and Claude` | work; `Clear` and `Side` taken back |
| 4 | Drag from the panel over the picture; typing "wasd" in the chat; drag and `S` over the picture | the camera moves only for the last two |
| 4 | `Ctrl+O`, a file chosen, `Ctrl+Q` | work |
| 5 | Panel open and collapsed, 1200 x 800, same start; the pictures compared beside the panel (every second pixel) | no difference. The collapsed state came from a build that starts collapsed, not from a click |
| 6 | Three backends with 1 and 2 frames in flight, each with 4 switches of the backend and 2 of the viewport; debug, validation layer | no message about the viewer; only the loader about layers of other programs |
| 6 | Resize, minimise, restore while paused | new picture at once, the viewer goes on |
| 7 | Changes through commands and Claude; `Undo` in the chat; camera moved in between; `Stop`; `Controls` while Claude works | right; the button is dimmed after another change; unsent text stays |
| 7 | `claude` missing | the message says what to do |
| 7 | Speech from a file (`RTX_VIEWER_VOICE_TEST`); short press of the microphone | the text goes to the input field and is not sent; "Too short" |
| 9 | Linux | open |

## Frame rate

Release, VSync off, `lucy.obj`, shared buffer and semaphore, one frame in flight, window 1600 x 900 before and after. The old viewport was smaller, so the
new version was also measured with a window of the old picture size.

| Backend | Before, picture 837 x 856 | After, picture 837 x 856 | After, picture 1600 x 900 |
|---------|---------------------------|--------------------------|---------------------------|
| Vulkan RT pipeline | 993 FPS, 0.093 ms | 1348 FPS, 0.090 ms | 992 FPS, 0.114 ms |
| Vulkan ray query | 989 FPS, 0.091 ms | 1356 FPS, 0.090 ms | 997 FPS, 0.116 ms |
| HIPRT | 752 FPS, 0.805 ms | 856 FPS, 0.705 ms | 653 FPS, 1.072 ms |

The middle column has a smaller window than the first one, so there is less to present as well. In the same window HIPRT is slower than
before, because the picture has twice the pixels.

The screenshots with a model and the frame rates are from the version that still moved the picture beside the panel.

## One unexplained exit

During the first measurement of HIPRT in the small window the viewer was no longer running after 6 seconds. There was no crash report of Windows, and
the log was overwritten by the next run. It did not happen again in 24 starts of the same size, 6 of them with exactly the same script. The
cause is unknown.

## Claude messages used: 4

Haiku, through the subscription login: two more statues (4 changes, taken back with one click), one stopped after a second, one "hello" sent by mistake
in the check of a missing `claude`, one rotation (3.1 s, 1 change).

## Not tested

- Linux: nothing was compiled or run.
- Real speech and holding the microphone button; the recording level was not seen.
- A download with its progress and `Cancel`; only the offer to download was looked at.
- `claude` installed but not signed in, and other Claude Code sessions with the new switches.
- With the mouse: `Front`, `Top`, `Reset`, VSync, frames in flight, shared semaphore, choosing another GPU, the copy buttons. The same operations are covered by unit tests or
  by the switch tests.
- A display that really has a scaling of 150 or 200 %, and moving the window between displays: the scaling was set with `RTX_VIEWER_UI_SCALE`.
- `Voice and Claude`, a conversation and a working Claude at every scaling. Looked at: 100 % all states; 150 % empty chat, small window, Controls, an error, an
  unavailable setting, a missing model; 200 % empty chat, Controls, `Voice and Claude`.
