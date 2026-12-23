# Validation Record: Windows Support

**Date**: 2026-12-23 | **Machine**: Windows 11 Pro, AMD Radeon RX 6800M (driver 26.10.1) + AMD
Radeon(TM) Graphics, MSVC 19.51, CMake 4.3.1, Vulkan SDK 1.4.370.0, HIP 7.15 (TheRock), LLVM 22.1.3

**Everything below was run on Windows only. Nothing in this feature was built or run on Linux**;
the open Linux checks are listed at the end. Numbers refer to [quickstart.md](quickstart.md).

## Checks on Windows

| # | Check | Result |
|---|-------|--------|
| 1 | Build of `debug` and `release` with `/W4 /WX` | PASS, no warnings from project code |
| 2 | `ctest` | PASS 87/87 in both presets |
| 3 | Configure with Clang | PASS: stops and names the developer prompt |
| 4 | Dumps of the three backends, debug build, 1198x862 | see below |
| 5 | `--frame-path cpu`, `gpu`, `--frames-in-flight 2` | PASS: bit-identical per backend and scene, 27 dumps |
| 6 | Frame rate, release, lucy | PASS, see below |
| 7 | 10 backend switches and 10 viewport moves, with 1 and 2 frames in flight, validation on | PASS: no error; memory 313-317 MB after the first round of backends, 261-296 MB for the viewport; handles level off near 800 and 660; last dump identical |
| 8 | `RTX_VIEWER_INTEROP_FAIL` = `buffer`, `semaphore`, `runtime` with Vulkan RT and HIPRT | PASS: CPU path, GPU path with CPU wait, drop to CPU wait at run time |
| 9 | Model under a folder and file name in Ukrainian, command line | PASS, name logged correctly |
| 9 | The same through the file dialog | **not run** (manual) |
| 10 | `-DRTX_ENABLE_HIPRT=OFF`, debug | PASS, 85/85 tests |
| 11 | Start outside the developer prompt, `PATH` = Windows directories only, no `HIP_PATH`, HIPRT | PASS, debug and release |
| 12 | `format-check`, `tidy` | PASS |
| 13 | Scripted resize, minimise and restore, three backends, 1 and 2 frames in flight | PASS, no validation message |
| 13 | Orbit, WASD, docking, device and backend selection by hand | **not run** (manual) |

Further runs: viewport on the integrated GPU falls back to `CPU (different GPUs)` with an identical
dump; without a HIP runtime at run time (library path in the binary changed) the viewer warns and
starts with Vulkan RT.

### Images (check 4, tolerance of feature 002)

| Scene | Vulkan RQ vs RT | HIPRT vs RT |
|-------|-----------------|-------------|
| cube | identical | identical |
| plane + lucy | identical | max difference 10, 6 outliers: **FAIL on the max criterion** |
| lucy | identical | max difference 27, 7 outliers: **FAIL on the max criterion** |

The HIPRT outliers are the deviation already recorded for Linux in
[feature 004](../004-hiprt-backend/validation.md) (lucy: max 27, 10 outliers there). It is
intersector rounding on shared edges and was not analysed again here.

### Frame rate (check 6)

| Backend | CPU path | GPU path | Ratio |
|---------|----------|----------|-------|
| Vulkan RT | 138 fps | 990 fps | 7.2 |
| Vulkan RQ | 138 fps | 984 fps | 7.1 |
| HIPRT | 134 fps | 704 fps | 5.3 |

HIPRT imports the viewport's semaphores on Windows as opaque Win32 handles (the timeline type is
refused first), so it reaches the semaphore level that ROCm 7.16 does not offer on Linux.

## Problems found by these runs

- AMD's Windows driver refused the ray query pipeline: research R8.
- A model open in another process could not be loaded: research R9, covered by a unit test.

## Linux: review and open checks

Done on Windows: the diff of shared and Linux code was reviewed (existing code moved; compiler flags,
package checks and commands unchanged), and the four Linux source files pass a syntax check with
Clang against a stub `unistd.h`. This does not replace a build.

Open, by the owner: checks L1-L5 of [quickstart.md](quickstart.md). In particular `rtx_core` is now a
static library, `cmake/FindHipRuntime.cmake` finds the libraries through a pattern, and
`.clang-tidy` has a new header filter and one more disabled check.
