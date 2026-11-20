# Quickstart & Validation: GPU-to-GPU Frame Path

Build, tests and gates as before (`cmake --preset debug -DHIP_PATH=…`, `cmake --build --preset
debug`, `ctest --preset debug`, `format-check`, `tidy`). The dev machine's discrete GPU is the
renderer and viewport device by default (same GPU); `--viewport-gpu "Radeon Graphics"` gives the
different-GPU case.

## Scripted checks

Image equality across modes (SC-002), per backend `B` in `vulkan-rt vulkan-rq hiprt` and model
`M` in `tests/data/cube.obj`, the 1M sphere, `cube.obj plane.obj`:

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/cpu.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend B --frame-path cpu M
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/gpu.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend B --frame-path gpu --frame-sync semaphore M
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/fif.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend B --frames-in-flight 2 M
```

Expected: `python3 tests/compare_frames.py /tmp/cpu.ppm /tmp/gpu.ppm` → `max_channel_diff: 0`
(same for `fif.ppm`); the log shows `Frame path: GPU, sync semaphore, frames in flight 1|2` and
the self-check lines `interop check: shared buffer available (via opaque fd)`, `shared semaphore
available`.

Frame rate (SC-001), cube, camera still, 8 s each:

```bash
RTX_VIEWER_LOG_STATS=1 timeout 8 ./build/debug/src/rtx-viewer --backend B --frame-path cpu tests/data/cube.obj
```

```bash
RTX_VIEWER_LOG_STATS=1 timeout 8 ./build/debug/src/rtx-viewer --backend B tests/data/cube.obj
```

Expected: GPU-path fps ≥ 3× CPU-path fps; `--frames-in-flight 2` not lower than 1.

Trace-time scope (SC-003): same runs on the 1M sphere; `stats: <B> avg … ms` within 5 % across
the three modes.

Required-level failures and different GPUs (US2):

```bash
./build/debug/src/rtx-viewer --frame-path gpu --viewport-gpu "Radeon Graphics" tests/data/cube.obj
```

Expected: exit 1 with `--frame-path gpu requested but different GPUs`; without the option the
viewer starts with `Frame path: CPU (different GPUs)` and all three controls disabled.

Switching (SC-004): `RTX_VIEWER_VALIDATION=1 RTX_VIEWER_SWITCH_TEST=10` and
`RTX_VIEWER_VIEWPORT_SWITCH_TEST=10` on the 1M sphere, each with `--frames-in-flight 1` and `2`:
no errors, RSS after the tenth within 10 % of the first, `Frame path` lines after every switch,
dump identical to the CPU-path dump.

CPU path unchanged (SC-005): the scripted checks of features 002–004 with `--frame-path cpu`.

## Manual scenarios

| # | Steps | Expected | Spec |
|---|-------|----------|------|
| 1 | Start, open Stats | `Frame path` section: buffer and semaphore available and on, frames in flight available and off; `Frame path: GPU`, `Sync: semaphore`, `Frames in flight: 1` | US1, US2 |
| 2 | Untick `Shared semaphore` | `Sync: CPU wait (turned off)`, frames-in-flight control disabled; image unchanged | US2-3 |
| 3 | Untick `Shared frame buffer` | `Frame path: CPU (turned off)`, both lower controls disabled, fps drops to the CPU figure | US2 |
| 4 | Re-tick both, tick `Frames in flight` | `Frames in flight: 2`, fps same or higher, orbiting feels one frame behind | US2-4 |
| 5 | Move the viewport to Renoir and back | all controls `unavailable (different GPUs)` then available again; path follows within one frame | US3 |
| 6 | Switch RT → RQ → HIPRT with frames in flight on | no glitch, `Frame path: GPU` after each, correct images | US3, SC-007 |
| 7 | Resize the window on the GPU path (both frames-in-flight settings) | no stretched or torn frame | Edge cases |
| 8 | Load a model while on the GPU path | controls disabled during the load, enabled after | US2-5 |

Record results in `validation.md` of this feature.
