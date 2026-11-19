# Contract: Command line and environment

```text
rtx-viewer [--backend <id>] [--gpu <name-substring>] [--viewport-gpu <name-substring>] [model.obj ...]
```

| Option | Environment (lower priority) | Meaning |
|--------|------------------------------|---------|
| `--backend <id>` | `RTX_VIEWER_BACKEND` | startup renderer backend (feature 002) |
| `--gpu <text>` | `RTX_VIEWER_GPU` | renderer device: case-insensitive substring of the device name, must match exactly one device of the startup backend's list and be selectable |
| `--viewport-gpu <text>` | `RTX_VIEWER_VIEWPORT_GPU` | viewport device: same matching against the presentable device list |

Both `--opt value` and `--opt=value` forms are accepted. `--help` lists all options.

## Resolution order at startup

1. Backend: as in feature 002 (`chooseStartupBackend`).
2. Renderer device: `--gpu` matched against that backend's device list; on no match / ambiguous
   / not selectable → message (contracts/ui.md) and the default of 002 (`pickDefaultDevice`).
3. Viewport device: `--viewport-gpu` matched against `presentDevices()`; on failure → message
   and the default (renderer's device if presentable, else first presentable).

## Debug hooks (scripted validation)

- `RTX_VIEWER_SWITCH_TEST=<n>` (002): now alternates backends using the default-device rule.
- `RTX_VIEWER_VIEWPORT_SWITCH_TEST=<n>` (new): after the command-line models are loaded,
  alternates the viewport between the first two presentable devices n times, one rebuild per
  frame cycle, logging duration and resident memory; the frame dump happens afterwards.
- `RTX_VIEWER_DUMP_FRAME`, `RTX_VIEWER_EXIT_AFTER_DUMP`, `RTX_VIEWER_LOG_STATS`: unchanged.

Startup log lines: `Renderer device: <name> (<reason for choice: option | default>)` and
`Viewport device: <name> (...)`.
