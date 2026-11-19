# Quickstart & Validation: Backend and Device Selection for Renderer and Viewport

Build, tests and quality gates: as in features 001/002 (`cmake --preset debug`,
`cmake --build --preset debug`, `ctest --preset debug`, `format-check`, `tidy`).

Dev machine devices (Vulkan enumeration order): `0` AMD Radeon Graphics (RADV RENOIR,
integrated), `1` AMD Radeon RX 6800M (RADV NAVI22, discrete), `2` llvmpipe (CPU).

## Scripted checks

Viewport on the integrated GPU, renderer on the discrete one; the frame must equal the default
run (SC-004):

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/default.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer tests/data/cube.obj
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/igpu_viewport.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --viewport-gpu "Radeon Graphics" tests/data/cube.obj
```

```bash
python3 tests/compare_frames.py /tmp/default.ppm /tmp/igpu_viewport.ppm
```

Expected: `max_channel_diff: 0`, log lines `Viewport device: AMD Radeon Graphics (RADV RENOIR)
(option)` and `Renderer device: AMD Radeon RX 6800M (RADV NAVI22) (default)`.

Ten viewport rebuilds on the 1M model (SC-002, SC-003):

```bash
RTX_VIEWER_VIEWPORT_SWITCH_TEST=10 RTX_VIEWER_DUMP_FRAME=/tmp/after.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer /path/to/big.obj
```

Expected: ten `Viewport moved to …` log lines each ≤ 2 s with stable RSS, no validation
messages, `after.ppm` equal to a plain dump.

Startup option errors (SC-005): `--gpu Renoir` → `AMD Radeon Graphics (RADV RENOIR) cannot be
used for rendering: Integrated GPU`; `--gpu Radeon` → `'Radeon' matches several devices: …`;
`--gpu nvidia` → `No device matches 'nvidia'`; `--viewport-gpu llvm` → viewport on llvmpipe (or
the "cannot present" message if the software device cannot present on this session).

## Manual scenarios

| # | Steps | Expected | Spec |
|---|-------|----------|------|
| 1 | Start, open Stats | `Renderer` section: backend radios, device radios with Renoir `(Integrated GPU)` and llvmpipe `(CPU / software device)` disabled, RX 6800M selected; summary `Renderer: Vulkan RT pipeline on AMD Radeon RX 6800M …`; `Viewport` section: `Vulkan` selected+disabled, device radios with presentable devices, RX 6800M selected | US1-1/2, US2-1, SC-001 |
| 2 | Click the Renoir entry under Viewport | Overlay `Rebuilding viewport on …`, short stall, image back, summary `Viewport: Vulkan on AMD Radeon Graphics …`; renderer unchanged; camera unchanged | US2-3, FR-009 |
| 3 | Switch the renderer backend while the viewport is on Renoir | Renderer switches (RT ↔ ray query) on the RX 6800M; viewport stays on Renoir | FR-011 |
| 4 | Click the selected viewport device again | nothing | US2 |
| 5 | Start a load, look at both sections | disabled until the load finishes | FR-007, FR-012 |
| 6 | Hover the disabled Renoir entry under Renderer | tooltip with the reason | FR-002 |
| 7 | Resize the window during a viewport rebuild (big model) | no reaction during the stall; new size applied right after | Edge cases |
| 8 | Run with `--backend vulkan-rq --viewport-gpu "Radeon Graphics"` and switch backends twice | Both backends on the RX 6800M, viewport stays on Renoir, images correct | US3, FR-011 |

Record results in `validation.md` of this feature.
