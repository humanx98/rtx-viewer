# Validation Record: VSync by Default

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M, window on the 100 Hz display

**Built and run on Windows only. Nothing here was built or run on Linux.**

| Check | Result |
|-------|--------|
| Build of `debug` and `release`, warnings as errors | PASS |
| `ctest`, both presets | PASS 87/87 |
| clang-format, clang-tidy (same files and options as the targets, run in parallel) | PASS |
| Startup, release, cube, Vulkan RT: variable unset / `1` / `0` | 98-100 / 98-100 / 1040-1070 fps |
| Checkbox at run time, release: on, off, on | 100, 1052, 98 fps; orbited view unchanged |
| Checkbox, debug with validation, 5 switches each: Vulkan RT with 1 and 2 frames in flight, HIPRT, Vulkan RQ on the CPU path | PASS: no validation message, renderer and frame path kept |
| Frame dump and exit, vsync on | PASS |
| 6 backend switches and 4 viewport moves, then dump, vsync on and off | PASS, dumps bit-identical, mode kept after each move |

The checkbox was clicked with window messages sent by a script, not by hand.

## Trace time with vsync

The cube with Vulkan RT reports 0.295 ms with vsync on and 0.065 ms with vsync off, about 4.5 times
less. The likely cause is lower GPU clocks when the GPU is mostly idle; clocks were not measured.
Compare backends with vsync off only.

## Open

- Linux: build, frame rate with vsync on and off, the checkbox, on X11 and Wayland.
- The 165 Hz display of the laptop, and moving the window between displays.
- A surface without an unsynchronised present mode (FR-004): not available on this machine.
