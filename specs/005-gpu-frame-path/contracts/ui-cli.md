# Contract: Stats panel and command line

## Stats panel, new `Frame path` section (after `Viewport`)

```text
Frame path
  [x] Shared frame buffer      available (via opaque fd)          | unavailable (different GPUs)
  [x] Shared semaphore         available                          | unavailable (timeout)
  [ ] Frames in flight (2)     available                          | unavailable (needs shared semaphore)
  Frame path: GPU | CPU (different GPUs) | CPU (forced by option) | CPU (check failed: …)
  Sync: semaphore | CPU wait (<reason>)
  Frames in flight: 1 | 2
```

- A checkbox is enabled only when the viewer is idle, the level is available and the previous
  level is effective; a level forced off by an option shows `(forced by option)` and is disabled.
- Toggling applies on the next idle frame (`UiActions::requestedInteropState`).
- The `stats:` log line (RTX_VIEWER_LOG_STATS) appends `| path GPU sync semaphore fif 2` etc.

## Command line (`main.cpp`, feature-003 conventions)

| Option | Environment | Values | Meaning |
|--------|-------------|--------|---------|
| `--frame-path` | `RTX_VIEWER_FRAME_PATH` | `auto` (default), `cpu`, `gpu` | `cpu` forces the CPU path; `gpu` requires the shared buffer, startup fails with `--frame-path gpu requested but <reason>` |
| `--frame-sync` | `RTX_VIEWER_FRAME_SYNC` | `auto`, `cpu`, `semaphore` | `semaphore` requires the shared semaphore (and implies the buffer) |
| `--frames-in-flight` | `RTX_VIEWER_FRAMES_IN_FLIGHT` | `1` (default), `2` | `2` requires the shared semaphore; the first frame is traced before anything is shown |

Invalid values → usage error (exit 2), as for other options. Required levels are checked after
the startup self-checks; the failure exits with code 1 after logging the reason.

## Messages / log

- `Frame path: <config> (<reasons>)` logged after every decision.
- Runtime drop: `Frame path: shared semaphore failed (<reason>); using CPU wait` (warn, once per
  configuration). No Messages-panel entry (FR-008/FR-010).
