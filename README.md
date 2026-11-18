# rtx-viewer

A Linux-only C++23 desktop viewer for comparing the ray tracing performance of several GPU
backends on identical scenes. It loads Wavefront OBJ meshes, shows them in a dockable viewport
rendered as world-space surface normals, lets you orbit (mouse) and move (WASD) the camera, and
displays the GPU time of the ray dispatch for the active backend. The first backend is the
Vulkan ray tracing pipeline (`VK_KHR_ray_tracing_pipeline`); Vulkan ray query and HIPRT follow.

The project rules live in [`.specify/memory/constitution.md`](.specify/memory/constitution.md);
the first feature is specified in
[`specs/001-vulkan-rt-obj-viewer/`](specs/001-vulkan-rt-obj-viewer/spec.md).

## Prerequisites

- Linux (X11 or Wayland), GCC 14+ or Clang 18+, CMake 3.28+, Ninja.
- The LunarG Vulkan SDK (headers, loader, `glslc`), set up for your shell:
  `source <sdk>/<version>/setup-env.sh`.
- A discrete GPU with hardware ray tracing and a driver exposing
  `VK_KHR_ray_tracing_pipeline`.
- System packages (Ubuntu / Debian names):

```bash
sudo apt install pkg-config libgtk-3-dev xorg-dev libwayland-dev libxkbcommon-dev clang-format clang-tidy
```

Configuration fails with a message naming the missing package or tool.

## Build, test, run

```bash
git submodule update --init --recursive
```

```bash
cmake --preset debug
```

```bash
cmake --build --preset debug
```

```bash
ctest --preset debug --output-on-failure
```

```bash
./build/debug/src/rtx-viewer
```

Use `--preset release` for an optimized build. The unit tests need no GPU or display.

## Quality gates

```bash
cmake --build --preset debug --target format-check tidy
```

`format` reformats in place. All project targets build with warnings as errors; third-party code
under `third_party/` (git submodules) is exempt.

## Controls

| Action | Effect |
|--------|--------|
| `File → Open OBJ…` (`Ctrl+O`) | Add an OBJ model to the scene |
| Stats → Backend | Switch between the Vulkan RT pipeline and Vulkan ray query backends |
| Left-drag in the Viewport | Orbit the camera |
| `W` / `A` / `S` / `D` | Move forward / left / back / right |
| `Ctrl+Q` | Quit |

`rtx-viewer [--backend vulkan-rt|vulkan-rq] [model.obj ...]` loads the given files at startup;
`--backend` (or `RTX_VIEWER_BACKEND`) picks the backend active at startup. The **Backend** radio
group in the Stats panel switches backends at runtime; backends the GPU cannot run are disabled
with the reason.

Environment variables: `RTX_VIEWER_VALIDATION=1|0` forces the Khronos validation layer on or off
(default: on in debug builds); `RTX_VIEWER_PREFER_SRGB=1` (debug builds) prefers an sRGB
swapchain format to check the sRGB compensation; `RTX_VIEWER_DUMP_FRAME=<file.ppm>` writes the
first rendered frame (after the command-line models are loaded) to a PPM file, and
`RTX_VIEWER_EXIT_AFTER_DUMP=1` closes the window afterwards.
`RTX_VIEWER_SWITCH_TEST=<n>` performs n backend switches before the dump and
`RTX_VIEWER_LOG_STATS=1` logs every stats refresh (scripted checks).

## Comparing backends

Dump one frame per backend from the same model and compare them (tolerance from the feature
spec: 99.9 % of pixels within 2/255, no pixel beyond 8/255):

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rt.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rt tests/data/cube.obj
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rq.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rq tests/data/cube.obj
```

```bash
python3 tests/compare_frames.py /tmp/rt.ppm /tmp/rq.ppm
```
