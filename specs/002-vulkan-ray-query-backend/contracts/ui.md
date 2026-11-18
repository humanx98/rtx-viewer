# Contract: User Interface additions

Everything from feature 001's UI contract stays. Additions:

## Stats panel

Order of content, top to bottom:

1. `Backend` section (`SeparatorText("Backend")`): one radio button per known backend, in list
   order, label = display name. The active backend is selected. An unsupported backend is
   disabled and followed on the same line by `(<reason>)` in dimmed text; hovering shows the
   reason as a tooltip. The whole section is disabled while a model is loading or a switch is in
   progress, and when no backend is active (NoDevice) all entries are disabled.
2. `GPU: <device name>` (or `GPU: none`)
3. `GPU trace time (avg 0.5 s): <x.xx> ms` and `FPS: <n>` — attributed to the active backend
   only; `—` while no sample exists (also right after a switch, until the first frame).
4. `Objects: <count>`
5. `Messages` area (unchanged).

The `Backend: <name>` line of feature 001 is replaced by the radio group (the selected entry is
the name).

## Interaction

| Action | Condition | Effect |
|--------|-----------|--------|
| Click a supported, non-active backend | Idle | `UiActions::requestedBackend` set; the app enters Switching |
| Click the active backend | any | nothing |
| Click a disabled backend | any | nothing (ImGui disabled item) |
| Any | Loading or Switching | selector disabled |

## Viewport overlay

While Switching: dim rectangle + centered text `Switching to <backend name>…` (same look as the
loading overlay). It is drawn on the frame in which the switch was requested; the window then
stalls until the switch completes.

## Messages

- `Failed to switch to <name>: <reason>` — switch failed; previous backend restored.
- `Failed to restore <name>: <reason>` — restoration failed; viewer is in the
  "rendering not available" state with the scene kept.
- `Unknown backend '<text>' (use vulkan-rt or vulkan-rq)` — bad `--backend` /
  `RTX_VIEWER_BACKEND` value at startup.
- `Backend '<name>' is not supported by <GPU>: <reason>; using <default>` — preferred startup
  backend unsupported.
