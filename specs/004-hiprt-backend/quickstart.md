# Quickstart & Validation: HIPRT Backend

## Prerequisites

- ROCm/HIP with `libamdhip64.so` and `libhiprtc.so`. Dev machine:
  `HIP_PATH=/home/humanx98/my_space/code/therock-tarball/install` (no `/opt/rocm`).
- Submodule: `git submodule update --init --recursive` (adds `third_party/HIPRT`).

Configure with the HIP root once (cached afterwards):

```bash
cmake --preset debug -DHIP_PATH=/home/humanx98/my_space/code/therock-tarball/install
```

Expected configure line: `HIPRT backend: enabled (HIP runtime at /home/humanx98/.../install)`.

```bash
cmake --build --preset debug
```

## Scripted checks

Image equality against the Vulkan backends (SC-001, FR-002, FR-014):

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rt.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rt tests/data/cube.obj
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/hiprt.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend hiprt tests/data/cube.obj
```

```bash
python3 tests/compare_frames.py /tmp/rt.ppm /tmp/hiprt.ppm
```

Expected: `result: PASS` (≥ 99.9 % within 2/255, max ≤ 8/255). Repeat with the 1M-triangle
sphere and `lucy.obj`, and against `vulkan-rq`.

Cold vs warm cache (SC-002, US2):

```bash
rm -rf build/debug/src/hiprt_cache && time RTX_VIEWER_DUMP_FRAME=/tmp/cold.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend hiprt tests/data/cube.obj
```

Expected: log `HIPRT: compiling kernels (cache cold)…`, first frame within 90 s, then
`build/debug/src/hiprt_cache` is non-empty; a second run logs `HIPRT: kernels loaded from cache`
and is ready within 3 s.

Switching among the three backends (SC-003), 1M model, validation on:

```bash
RTX_VIEWER_VALIDATION=1 RTX_VIEWER_SWITCH_TEST=10 RTX_VIEWER_DUMP_FRAME=/tmp/after.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer /path/to/big.obj
```

Expected: ten `Backend switched to …` lines cycling RT → RQ → HIPRT, no error, RSS after the
tenth within 10 % of the first, `after.ppm` equal to a plain dump.

Trace-time stability (SC-004): `RTX_VIEWER_LOG_STATS=1 ./build/debug/src/rtx-viewer --backend
hiprt /path/to/big.obj`, hold the camera still for 10 s: ten `stats: HIPRT avg … ms` lines
within ±10 % of their median.

Without HIPRT (SC-005, US4):

```bash
cmake --preset release -DRTX_ENABLE_HIPRT=OFF && cmake --build --preset release && ctest --preset release
```

Expected: configure line `HIPRT backend: disabled (option off …)`, all tests pass,
`./build/release/src/rtx-viewer --backend hiprt` → `Unknown backend 'hiprt'`. Also: configure
with the option on but `-DHIP_PATH=/nonexistent` and no `/opt/rocm` → `disabled (HIP runtime
not found …)`, still builds.

Startup without a usable HIP runtime while built in (FR-012): temporarily rename the HIP
library directory (or run with `RTX_HIP_LIB_DIR` pointing nowhere via a scratch build) →
HIPRT listed disabled with `HIP runtime not found`, the viewer starts on Vulkan.

## Manual scenarios

| # | Steps | Expected | Spec |
|---|-------|----------|------|
| 1 | Start, open cube, select HIPRT in Renderer | Cube identical to the Vulkan backends; `Renderer: HIPRT on AMD Radeon RX 6800M`; device list shows the HIP devices (Renoir disabled `Integrated GPU`) | US1, FR-006 |
| 2 | Delete `hiprt_cache`, select HIPRT | Overlay `Compiling HIPRT kernels…` for a frame, stall, then the image | US2-1, FR-008 |
| 3 | Restart, select HIPRT | Overlay `Switching to HIPRT on …`, ready within 3 s | US2-2 |
| 4 | Orbit/WASD on HIPRT | Same controls, continuous update | US1-4 |
| 5 | Open a second model on HIPRT, then switch to RT and back | Both objects, placements kept, stats reset on each switch | US1-6, US3-2 |
| 6 | Read trace time on the three backends, 1M model, camera still | Same label/units; each stable | US3-1, SC-004 |
| 7 | Open `tests/data/garbage.obj` on HIPRT | Error message, scene unchanged | US1-5 |

Record results in `validation.md` of this feature.
