# Validation Record: Pause Rendering

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M, integrated AMD GPU, 100 fps
with vsync

**Built and run on Windows only. Nothing here was built or run on Linux.**

| Check | Result |
|-------|--------|
| Build of `debug` and `release`, warnings as errors | PASS |
| `ctest`, both presets | PASS 118/118 |
| clang-format, clang-tidy (same files and options as the targets, run in parallel) | PASS |
| 60 clicks on the button | 30 pauses, 30 resumes |
| Frame dump with each backend; 6 backend switches and 4 viewport moves, then dump | PASS, exit code 0; both Vulkan backends and the run with switches bit-identical |
| HIPRT dump against Vulkan, `cornellpot.obj` | 1 pixel of 716 472 differs by more than the tolerance; see below |

The button was clicked with window messages sent by a script, not by hand.

## GPU load

Release build, `cornellpot.obj`, window untouched, 3-4 s per value. Load is the sum over all GPU
engines of the process (Windows counter "GPU Engine"), so it can exceed 100 %.

| Backend | vsync | Before | Paused | Resumed |
|---------|-------|--------|--------|---------|
| Vulkan RT | on | 24.2 %, 100 fps | 1.2 % | 24.3 %, 98 fps |
| Vulkan RQ | on | 23.8 %, 98 fps | 1.3 % | 23.8 %, 98 fps |
| HIPRT | on | 25.9 %, 100 fps | 1.3 % | 25.5 %, 98 fps |
| Vulkan RT | off | 150 %, 1040 fps | 1.3 % | 141 %, 926 fps |
| Vulkan RQ | off | 158 %, 1022 fps | 1.4 % | 158 %, 1014 fps |
| HIPRT | off | 165 %, 826 fps | 1.4 % | 154 %, 744 fps |

The CPU load while paused was 0-2 % of one core (7-125 % before). The rest of the GPU load is the
window itself, redrawn four times per second. Fan noise, power and clocks were not measured.

## Cases while paused

Debug build with the validation layer, each backend with one and two frames in flight. After every
step the paused picture was compared with the picture after resuming: identical in all cases, and no
validation message.

| Step | Frames traced while paused |
|------|----------------------------|
| Nothing; dragging in the Viewport; VSync off; frames in flight on; frame path to CPU and back to GPU | 0, picture unchanged |
| Window smaller, window back to its size | 1 each |
| Viewport to the integrated GPU and back | 1 each |
| Each of the other two backends and back | 1 each |
| Open a second model through the file dialog (Vulkan RT only) | 1 |

Assistant while paused (Vulkan RT): typing and sending, recording with the microphone button and its
running time, recognition of the recording and of a file (11 s of speech in 1.0 s).

## HIPRT pixel

Renderers and kernels are not changed by this feature. Single pixels on triangle edges are a known
deviation of HIPRT ([feature 004](../004-hiprt-backend/validation.md)); this one was not compared with
a build from before the feature.

## Open

- Linux (T008): build, pause and resume, waiting for events on X11 and Wayland.
- Another renderer GPU while paused: this machine has only one that can be selected.
- Progress of a model download while paused: not run; it uses the same redraw rate as recognition.
- Dragging the window border or a panel divider by hand while paused; every new size traces a frame.
