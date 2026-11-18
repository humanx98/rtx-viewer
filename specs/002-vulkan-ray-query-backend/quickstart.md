# Quickstart & Validation: Vulkan Ray Query Backend and Runtime Backend Switching

Prerequisites, build and quality gates are those of feature 001
([specs/001-vulkan-rt-obj-viewer/quickstart.md](../001-vulkan-rt-obj-viewer/quickstart.md)).
`python3` is needed for the frame comparison script.

## Build and tests

```bash
cmake --preset debug
```

```bash
cmake --build --preset debug
```

```bash
ctest --preset debug --output-on-failure
```

Expected: feature 001 tests, `backend_registry` tests, `header_isolation` and
`compare_frames_selftest` all pass.

## Scripted image comparison (SC-001, FR-002)

Dump one frame per backend from the same scene and window size, then compare:

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rt.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rt tests/data/cube.obj
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rq.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rq tests/data/cube.obj
```

```bash
python3 tests/compare_frames.py /tmp/rt.ppm /tmp/rq.ppm
```

Expected: `result: PASS` (≥ 99.9 % within 2/255, max diff ≤ 8). Repeat with a ~1M-triangle
model (see feature 001 validation for how one was generated).

## Manual scenarios

| # | Steps | Expected | Spec |
|---|-------|----------|------|
| 1 | Start with no options | Stats shows the `Backend` radio group with `Vulkan RT pipeline` selected and `Vulkan ray query` enabled (dev GPU supports both) | FR-006, FR-014 |
| 2 | Start with `--backend vulkan-rq`, open `cube.obj` | Ray query selected; cube looks identical to the RT pipeline run (face colors, background, framing) | US1 |
| 3 | Load a model, move the camera, click the other backend | Overlay `Switching to …` appears, window may stall briefly, then the same view renders with the new backend; `Objects` unchanged; camera unchanged | US2-2/3/4, FR-010–012 |
| 4 | Click the already selected backend | Nothing happens | US2-5 |
| 5 | Switch 10 times in a row on the 1M-triangle model | No message in Messages; scene still renders; each switch ≤ 5 s | SC-002, SC-003 |
| 6 | Read `GPU trace time` with each backend, camera still, 10 readings each | Values within ±10 % of their median; same label and units; the value right after a switch is `—` then only the new backend's average | US3, FR-015/016, SC-004 |
| 7 | Start a load, look at the selector | Disabled until the load finishes | US2-7, FR-009 |
| 8 | `--backend nonsense` | Message `Unknown backend 'nonsense' …`, default backend active | FR-016a |
| 9 | Hide one extension from the driver (e.g. `RADV_DEBUG=noraytracing`-style or a GPU without ray query) | That backend disabled with a reason; the other works as in feature 001 | SC-005, FR-007 |
| 10 | Resize the window during a switch (start a switch on the 1M model, then drag) | No reaction during the stall; new size applied right after | Edge cases |

Record results in `validation.md` of this feature.
