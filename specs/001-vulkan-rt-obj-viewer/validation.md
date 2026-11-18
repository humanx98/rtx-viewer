# Validation Record: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

**Date**: 2026-11-06 | **Machine**: Linux (Wayland session), AMD Radeon RX 6800M (RADV NAVI22),
Vulkan SDK 1.4.363.1, GCC 15.2 | **Build**: `debug` preset with the Khronos validation layer
on (plus `release` for the large-model timing)

Scenario numbers refer to [quickstart.md](quickstart.md). "Auto" scenarios were driven from the
command line (`rtx-viewer <files...>` plus `RTX_VIEWER_DUMP_FRAME` / `RTX_VIEWER_EXIT_AFTER_DUMP`)
and the dumped RGBA32F frame was inspected; "Manual" scenarios need a person at the window.

## Automated gates

| Gate | Result |
|------|--------|
| `cmake --preset debug` / `release` configure and build, `-Werror` | PASS, zero warnings |
| `ctest --preset debug` (47 Catch2 tests + header isolation check) | PASS 48/48 |
| `format-check` (clang-format) | PASS |
| `tidy` (clang-tidy, warnings as errors) | PASS (second run, after fixing 54 findings) |
| Validation layer during scenarios 1, 3, 4, 5, 10, 13 | no warnings or errors reported |

## Scenarios

| # | Mode | Result | Notes |
|---|------|--------|-------|
| 1 | Auto | PASS | Window with `Viewport` and `Stats` panels opens; renderer created on the RX 6800M; the integrated Renoir GPU and llvmpipe are rejected by the device policy. Empty scene renders the background (every ray misses the zero-instance TLAS). |
| 2 | Manual | PASS (2026-11-18, project owner) | Cancel of the native dialog. |
| 3 | Auto | PASS | `cube.obj`: frame 1597x1149, cube centered and fully visible; +Y face (144,240,144), +X face (240,144,144), +Z face (144,144,240); background (26,26,26) = 0.1 mapped to 8 bit. GPU trace time 0.53 ms. |
| 4 | Auto | PASS | `quad_faces.obj` added after three failed files (see #10); `Objects` count increments. `cube.obj` + `plane.obj`: two-instance TLAS renders without validation messages; the normalized plane lies inside the normalized cube, so the frame equals the cube-only frame, as expected for overlapping objects. |
| 5 | Auto | PASS | ~1M-triangle sphere (999 698 triangles, 36 MB OBJ): loaded, BLAS/TLAS built and first frame rendered 1.4 s after process start (release build, startup included). GPU trace time 0.43 ms at 1597x1149. Loading overlay not observed (automated run). |
| 6 | Manual | PASS (2026-11-18, project owner) | Orbit / WASD feel; camera controller logic is covered by unit tests. |
| 7 | Manual | PASS (2026-11-18, project owner) | Input ignored outside the Viewport panel. |
| 8 | Manual | PASS (2026-11-18, project owner) | Camera inside / far away. |
| 9 | Manual | PASS (2026-11-18, project owner) | Resize, undock, minimize. |
| 10 | Auto | PASS | `bad_index.obj`, `empty.obj`, a missing path: each logged `Failed to load <file>: <reason>`, no crash, scene unchanged until `quad_faces.obj` loaded. |
| 11 | Manual | PASS (2026-11-18, project owner) | Render-time stability over 10 s. |
| 12 | Manual | pending | No capable GPU (`VK_ICD_FILENAMES` with llvmpipe only). The policy path is unit tested. |
| 13 | Auto | PASS (partial) | `RTX_VIEWER_PREFER_SRGB=1` selects `B8G8R8A8Srgb`, logs "sRGB compensated", runs without validation messages. Visual identity with the UNORM run not checked. |

## clang-tidy

First run: 54 findings (special member functions, redundant member initializers, missing
parentheses, designated initializers, implicit widening, unchecked optional access, const member
functions) plus GCC module-scanning flags that clang could not parse; fixed in code,
`CMAKE_CXX_SCAN_FOR_MODULES OFF`, and three noisy checks disabled in `.clang-tidy`
(`performance-enum-size`, `cppcoreguidelines-pro-type-vararg` for ImGui's printf-style API,
`cppcoreguidelines-macro-usage` for the `RTX_VK_TRY` / `RTX_VK_ASSIGN` result macros).
Second run: clean.

## Debug aids added for validation

- `rtx-viewer [model.obj ...]` loads the given files at startup through the same path as
  File → Open.
- `RTX_VIEWER_DUMP_FRAME=<file.ppm>` writes the first frame rendered after all command-line
  models are loaded (binary PPM, RGB clamped to 8 bit); `RTX_VIEWER_EXIT_AFTER_DUMP=1` then
  closes the window.
- `RTX_VIEWER_VALIDATION=1|0` forces the validation layer on or off.
