# Quickstart and Validation: Viewer UI with a Floating Panel

`RTX_VIEWER_UI_SCALE=1|1.5|2` and `RTX_VIEWER_WINDOW=<w>x<h>` set scaling and size. C: uses the limits of the Claude subscription.

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release`; `ctest`, `format-check`, `tidy` | no warnings, pass |
| 2 | Screenshots at 100, 150, 200 % and in a small window: chat empty, with a conversation, working; Controls; Voice and Claude; collapsed; error; unavailable setting | SC-001 |
| 3 | Every control with the mouse, then `/undo` | same state as before |
| 4 | Drag and keys over the panel and over the picture | only the picture moves the camera |
| 5 | Frame an object, reset, front, side, top with the panel open and collapsed | in the middle of the window; the panel changes nothing in the picture |
| 6 | Resize, minimise, pause, every backend with the panel open; validation layer on | no message, no wrong picture |
| 7 | C: a message that changes something; `Undo` in the chat; another change in between; `Stop`; switch the mode meanwhile | as in the specification |
| 8 | FPS with VSync off before and after, same model, both sizes of the picture | SC-003 |
| 9 | Linux: 1 to 8 | open |
