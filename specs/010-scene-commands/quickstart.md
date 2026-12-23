# Quickstart and Validation: Scene Operations and Text Commands

`RTX_VIEWER_COMMANDS` runs commands without typing (see [contracts/commands.md](contracts/commands.md)).

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release` | no warnings |
| 2 | `ctest` for both presets, `format-check`, `tidy` | pass |
| 3 | Every command of the contract on each backend, debug build with validation | right answers, no validation message |
| 4 | Frame dump after the same commands on each backend | equal within the tolerance |
| 5 | Commands, then backend switches and viewport moves, then dump | same picture as without switches |
| 6 | Commands, then `/undo` until nothing is left, then dump | bit-identical to a dump without commands |
| 7 | Edits in consecutive frames with `--frames-in-flight 2` and on the CPU path | no validation message, right picture |
| 8 | Pause, then edit | one frame per edit that changes the picture, stays paused |
| 9 | Move `lucy` and `cube`, release build | time from the log, under 5 ms |
| 10 | Wrong commands, objects, numbers | helpful answers, nothing changes |
| 11 | Type commands by hand; File > Open | works; table is readable |
| 12 | `/add` from `assets/` and from `RTX_VIEWER_ASSETS` | found by name |
| 13 | Delete `lucy`, watch the memory of the process; `/undo` | memory drops by the mesh; time of the undo from the log |
| 14 | Delete, then move, damage or replace the file, `/undo` | error with the path, repeatable; or restored with a note |

On Linux: checks 1-14 with GCC and Clang.
