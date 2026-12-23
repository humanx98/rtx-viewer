# Quickstart and Validation: The Whole Viewer Through the Chat

`RTX_VIEWER_COMMANDS="<command>;<sentence>;..."` runs messages without typing and logs the answers. C: uses the limits of the
Claude subscription.

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release`; `ctest`, `format-check`, `tidy` | no warnings, pass |
| 2 | Every command of [contracts/operations.md](contracts/operations.md), with `/undo` after each change | the answers of the contract; state as before |
| 3 | A sentence with a scene change, a camera change and a setting; one `/undo` | all three back |
| 4 | Each backend: switch to the others and undo; the viewport GPU too; running and paused; validation layer on | no validation message, same picture as before |
| 5 | Backend switch with two frames in flight; one undo | the same levels as before |
| 6 | Drag twice, WASD, click VSync, drag, `/undo` three times | camera, VSync, camera |
| 7 | Hide an object, switch the backend, show it; compare with never hidden | the same picture |
| 8 | Clear three meshes, `/undo`; the same with one file missing | everything back; the missing one is named |
| 9 | Snapshots: no name, a name twice, Ukrainian name, `../x`, `C:\x`, `CON`; paused; minimised | files, `_2`, refusals |
| 10 | Frame a small, a large and a far object; look at the picture | inside the borders |
| 11 | Speech at once: on, off, while a message is worked on, with text in the field | FR-025, FR-026 |
| 12 | Phrase sets, old and new, through the viewer | SC-001, SC-002 |
| 13 | C: a few messages that use camera, settings, clear, hide, snapshot | right, one step of undo each |
