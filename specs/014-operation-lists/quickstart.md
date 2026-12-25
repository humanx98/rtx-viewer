# Quickstart and Validation: Many Operations in One Call

`RTX_VIEWER_COMMANDS="<command>;<sentence>;..."` runs messages without typing and logs the answers. C: uses the limits of the
Claude subscription.

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release`; `ctest`, `format-check`, `tidy` | no warnings, pass |
| 2 | `run_list` through the server of other sessions: 400 entries, then one `/undo`, on each backend, validation layer on | one build of the top level each, no validation message, same picture as before |
| 3 | A list that fails in the middle, after changing camera and VSync | nothing changed |
| 4 | A list with models that are not loaded | loaded, then all at once |
| 5 | The same scene with 400 single calls | time for comparison |
| 6 | Session that may only read: questions, changes, a mixed list | answered, refused, refused |
| 7 | C: 100 pairs of `lucy` on `cube` in 10 x 10; snapshot; `/undo` | SC-001 to SC-003 |
| 8 | Start without a message; without Claude Code; not signed in | no process, no port; clear message, Claude stays selected |
