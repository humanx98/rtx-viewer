# Validation Record: Scene Operations and Text Commands

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M, integrated AMD GPU

**Built and run on Windows only. Nothing here was built or run on Linux.**

Numbers refer to [quickstart.md](quickstart.md).

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release`, warnings as errors | PASS |
| 2 | `ctest`, both presets | PASS 169/169 |
| 2 | clang-format; clang-tidy (all Windows sources, run in parallel; the files changed later again) | PASS |
| 3 | Every command, each backend, debug build with validation | PASS, same answers, no validation message |
| 4 | Picture after 31 commands, RT pipeline against ray query | bit-identical |
| 4 | The same against HIPRT | **outside the tolerance**: 6 of 716 472 pixels, see below |
| 4 | Picture after 11 commands (copy, mirror, matrix with skew, delete, undo, rename) | all three backends bit-identical |
| 5 | The 11 commands, then 3 backend switches and 2 viewport moves, each backend | bit-identical to no switches |
| 6 | Everything taken back with `/undo`, each backend | bit-identical to no commands |
| 7 | The 11 commands with 2 frames in flight, and on the CPU path, each backend | bit-identical, no validation message |
| 8 | 11 messages while paused, each backend, 1 and 2 frames in flight | 8 changes of the scene, 8 frames; stays paused; same picture after resuming |
| 9 | Time to move an object | see below |
| 10 | 12 wrong inputs | helpful answers, scene unchanged |
| 11 | Typing into the panel; File > Open through the dialog, then `/undo` twice (RT pipeline) | PASS |
| 12 | `/add` from `assets/` and from `RTX_VIEWER_ASSETS` (RT pipeline) | PASS |

Checks 5, 6 and 7 were run before the last small clean-up of the code; 1-4 and 8-12 after it, with
pictures bit-identical to those from before it. After check 8 only the layout of `/help` and the numbering
of names with leading zeros were changed.

Keys and clicks were window messages sent by a script, not made by hand.

## HIPRT pixels

`compare_frames.py` reports FAIL: 99.999 % of the pixels are within 2/255, but 6 single pixels on triangle
edges differ by up to 16/255 (limit 8). Single pixels on triangle edges are a known deviation of HIPRT
([feature 004](../004-hiprt-backend/validation.md), [feature 009](../009-pause-rendering/validation.md)).

## Time to move an object

Release build, 30 moves by 0.01, `cube` and `lucy` (448 880 triangles) in the scene. The time is that of
the renderer call on the CPU, including the build of the top level and waiting for it.

| Backend | `lucy`, median (longest) |
|---------|--------------------------|
| Vulkan RT | 0.31 ms (0.36) |
| Vulkan RQ | 0.31 ms (0.36) |
| HIPRT | 1.37 ms (1.56) |

An earlier run gave 0.46, 0.58 and 1.33 ms for `lucy` and 0.68, 0.66 and 1.34 ms for `cube`: the time does
not grow with the number of triangles. The debug build needs 3-5 ms with HIPRT, 10.5 ms for the first move.

## Releasing deleted meshes (added later the same day)

After FR-030 to FR-033 were implemented: both builds without warnings, `ctest` 176/176 in both presets,
clang-format and clang-tidy (all Windows sources) PASS. Checks 1-12 above are from before this change.

| Check | Result |
|-------|--------|
| Three objects (one a duplicate, one with skew) deleted and taken back, debug with validation, each backend | bit-identical to never deleting them, also after 3 backend switches; no validation message |
| Then everything taken back, 2 frames in flight, each backend | bit-identical to no commands |
| The same scene, Vulkan against HIPRT | 7 pixels outside the tolerance, by up to 57/255; the same before the delete |
| 14: file missing, then damaged, then back; then replaced by another model (RT pipeline, paused) | two errors with the full path; restored with the same picture; restored with a note; 9 changes, 9 frames |

Memory in RAM (working set) of the release build, in MB, starting with `cube`; `lucy` has 8.1 MB of
vertices and indices. "Before" is the build of commit 66fcec6.

| | `lucy` added | deleted | 5 times `lucy`, loaded separately | all deleted |
|-|-------------|---------|-----------------------------------|-------------|
| Vulkan RT, before | 290.1 | 290.2 | 331.2 | 331.1 |
| Vulkan RT, now | 318.3 | **310.4** | 351.0 | **310.4** |
| HIPRT, before | 270.5 | 270.5 | 312.0 | 311.9 |
| HIPRT, now | 298.1 | **290.0** | 331.5 | **290.8** |

The drop is the size of the mesh each time. The start values differ by about 28 MB only because
the older program ran under another file name: the present one under that name starts with the same 281 MB. The committed memory ("private bytes")
with Vulkan stays 135 MB (5 times: 404 MB) above the start after deleting, in both programs: most likely
GPU memory that the Vulkan allocator keeps for reuse. It did not grow over 5 deletes and undos. The working set
was measured with the RT pipeline and HIPRT only.

Time of `/undo` of the deleted `lucy`, from the key press to the object in the renderer, median of 5
(longest): Vulkan RT 178 ms (189), before 47 (56); HIPRT 258 ms (260), before 125 (129). A second run gave
210 ms for Vulkan RT, 209 for ray query and 262 for HIPRT.

## Open

- Linux (T017): build with GCC and Clang, all checks above.
- Another renderer GPU after edits: this machine has only one that can be selected.
- Scenes with very many objects; the largest had 5.
- Commands entered by voice.
