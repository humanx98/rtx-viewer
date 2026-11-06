# Quickstart & Validation: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

How to build the feature and prove it works end to end. Interfaces are described in
[contracts/](contracts/); types in [data-model.md](data-model.md).

## Prerequisites

- Linux (X11 or Wayland), GCC 14+ (dev machine: 15.2), CMake 3.28+, Ninja.
- Vulkan SDK with `glslc`, environment set up (`source <sdk>/setup-env.sh`, so `VULKAN_SDK` is
  set). Dev machine: 1.4.363.1.
- A discrete GPU with hardware ray tracing and a driver exposing `VK_KHR_ray_tracing_pipeline`
  (dev machine: AMD Radeon RX 6800M on RADV).
- System packages (Ubuntu names) — not yet installed on the dev machine: clang-format, clang-tidy;
  needed by submodules: GTK3 and X11/Wayland development headers:

```bash
sudo apt install clang-format clang-tidy pkg-config libgtk-3-dev xorg-dev libwayland-dev libxkbcommon-dev
```

Configuration fails with a message naming the missing package if any of these is absent.

## Build and unit tests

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

Expected: all Catch2 tests pass. The test executable must also pass on a machine without a GPU or
display (it links no Vulkan/GLFW libraries).

## Quality gates

```bash
cmake --build --preset debug --target format-check tidy
```

Expected: no formatting differences, no clang-tidy findings, build has zero warnings
(`-Werror`).

## Run

```bash
./build/debug/src/rtx-viewer
```

## Scripted runs

For repeatable checks without the file dialog, models can be given on the command line and the
first rendered frame dumped to a file:

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/cube.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer tests/data/cube.obj
```

The dump is the renderer's RGBA32F frame (before presentation), so it checks rendering, not the
swapchain path. Results of the runs done so far are in [validation.md](validation.md).

## Manual validation scenarios

Use the OBJ fixtures in `tests/data/` plus at least one large model (~1M triangles, e.g. a
scanned statue from a public 3D scan repository).

| # | Steps | Expected result | Spec |
|---|-------|-----------------|------|
| 1 | Start the app | Window with `Viewport` and `Stats` panels; dark gray viewport; Stats shows `Backend: Vulkan RT pipeline`, the discrete GPU name, a GPU trace time and FPS that update | US1-1, FR-001/002, US3-1/4 |
| 2 | `File → Open OBJ…`, cancel | Nothing changes, no message | US1-4, FR-010 |
| 3 | Open `cube.obj` | Cube centered and fully visible; each face one flat color; face pointing to +X mostly red, +Y mostly green, +Z mostly blue | US1-3, FR-013, SC-006 |
| 4 | Open `offset_huge.obj`, then a tiny mesh | Each new object appears centered and scaled into the same [-1, 1] cube, overlapping earlier ones; `Objects` count increases | US1-5, FR-007/008, SC-004 |
| 5 | Open the ~1M-triangle model | Viewport freezes with `Loading <file>…` overlay, window still moves/resizes, `Open OBJ…` disabled; model then appears and rendering resumes | FR-011, SC-002 |
| 6 | Left-drag in viewport; hold W, A, S, D | Orbit around the center (no flip over the poles); smooth movement whose speed does not change with FPS | US2-1..3, FR-018/019 |
| 7 | Move the mouse to Stats panel, press W | Camera does not move | US2-4, FR-020 |
| 8 | Fly inside a model / far away | Inside surfaces colored by stored normal (inverted winding visible), background elsewhere | Edge cases, FR-013 |
| 9 | Resize window, undock and resize Viewport panel, minimize | Image always fills the panel without stretching; no errors when minimized | US1-6, FR-015 |
| 10 | Open `empty.obj`, `bad_index.obj`, a `.png` renamed to `.obj`, a deleted file path | Each shows `Failed to load <file>: <reason>`; scene unchanged | US1-7, FR-009, SC-005 |
| 11 | Leave camera still for 10 s, read GPU trace time 10 times | Values within ±10 % of their median | SC-007 |
| 12 | Run with `VK_ICD_FILENAMES` pointing only to llvmpipe (or on a machine without a capable GPU) | App starts, Viewport shows `Ray traced rendering is not available: …`, no crash | FR-003, SC-008 |
| 13 | If the surface offers only sRGB formats (force via a debug env var `RTX_VIEWER_PREFER_SRGB=1`) | Colors identical to the UNORM run (a 0.5 value looks mid-gray) | FR-012d |

Scenario 13 needs a debug-only switch in the Viewport that prefers an sRGB surface format when
available; it exists only for this check.
