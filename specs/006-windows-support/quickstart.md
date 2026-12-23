# Quickstart & Validation: Windows Support

## Prerequisites on Windows

Visual Studio 2026 with "Desktop development with C++" (includes CMake and Ninja), Git, the LunarG
Vulkan SDK, a ray tracing GPU. Optional: a HIP distribution with `HIP_PATH` set; LLVM for the
formatting and static analysis targets; Python 3 for the comparison script.

## Build and run

In an x64 developer PowerShell or command prompt of Visual Studio, in the repository root:

```powershell
git submodule update --init --recursive
```

```powershell
cmake --preset debug
```

```powershell
cmake --build --preset debug
```

```powershell
ctest --preset debug --output-on-failure
```

```powershell
.\build\debug\src\rtx-viewer.exe tests\data\cube.obj
```

## Checks on Windows

| # | Check | Expected |
|---|-------|----------|
| 1 | Clean configure and build, `debug` and `release` | no warnings from project code |
| 2 | `ctest` for both presets | all pass |
| 3 | Configure with another compiler | error that names the developer prompt |
| 4 | Dump of each backend (`RTX_VIEWER_DUMP_FRAME`, `RTX_VIEWER_EXIT_AFTER_DUMP=1`) for the cube, cube + plane, lucy | within tolerance of the Vulkan RT dump (`tests/compare_frames.py`) |
| 5 | Dumps with `--frame-path cpu`, `gpu`, `--frames-in-flight 2` | identical per backend |
| 6 | `RTX_VIEWER_LOG_STATS=1` on both frame paths | GPU path at least 3 times the CPU-path frame rate |
| 7 | `RTX_VIEWER_SWITCH_TEST=10`, `RTX_VIEWER_VIEWPORT_SWITCH_TEST=10` | no error, memory and handle count stable |
| 8 | `RTX_VIEWER_INTEROP_FAIL=buffer`, `semaphore`, `runtime` | fallback as in feature 005 |
| 9 | Model in a folder with a Ukrainian name, from the command line and the file dialog | loads, name shown correctly |
| 10 | `-DRTX_ENABLE_HIPRT=OFF` | builds, two backends, tests pass |
| 11 | Start from a normal prompt with a minimal `PATH` | all backends work |
| 12 | `format-check`, `tidy` | pass |
| 13 | Manual: orbit, WASD, docking, resize, minimise, device and backend selection | as on Linux |

## Checks on Linux (by the owner)

| # | Check | Expected |
|---|-------|----------|
| L1 | `cmake --preset debug` / `release` with the known `HIP_PATH`, build with GCC and Clang | no warnings, same `HIPRT backend:` line as before |
| L2 | `ctest`, `format-check`, `tidy` | pass |
| L3 | Scripted checks of [feature 005](../005-gpu-frame-path/quickstart.md) for all backends | same results as its validation record, `opaque fd`, HIPRT with the CPU wait |
| L4 | `RTX_VIEWER_SWITCH_TEST=10` with `ls /proc/<pid>/fd` before and after | number of descriptors stable |
| L5 | HIPRT kernel cache | still in `build/<preset>/src/hiprt_cache` |
