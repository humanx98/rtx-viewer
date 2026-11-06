# Contract: User Interface

What the user sees and can do. Labels are exact unless marked as examples.

## Window layout

- Main window titled `rtx-viewer`, with an ImGui dockspace filling it.
- **Menu bar**: `File` → `Open OBJ…` (shortcut `Ctrl+O`), `Quit` (`Ctrl+Q`). `Open OBJ…` is
  disabled while a model is loading.
- **Viewport panel** (dockable, title `Viewport`): shows the rendered frame at 1:1 pixel size,
  filling the panel's content area. Default dock: center, largest area.
- **Stats panel** (dockable, title `Stats`), default dock: right side:
  - `Backend: Vulkan RT pipeline`
  - `GPU: <device name>` (e.g. `GPU: AMD Radeon RX 6800M (RADV NAVI22)`)
  - `GPU trace time (avg 0.5 s): <x.xx> ms`
  - `FPS: <n>`
  - `Objects: <count>`
- **Messages**: errors and notices appear in a `Messages` area at the bottom of the Stats panel,
  newest first, each with the file name and reason; they stay until the user clears them with a
  `Clear` button.

## Interaction

| Action | Condition | Effect |
|--------|-----------|--------|
| `File → Open OBJ…` | Idle or NoDevice | Native dialog with filters `OBJ files (*.obj)` and `All files` |
| Confirm a file | — | Enter Loading: overlay `Loading <file name>…` over the frozen image; rendering and camera paused |
| Cancel dialog | — | Nothing changes, no message |
| Load succeeds | — | Object added, camera reset to default view, rendering resumes |
| Load fails | — | Message `Failed to load <file name>: <reason>`, scene unchanged, rendering resumes |
| Left-drag in Viewport | panel hovered or focused, Idle | Orbit camera |
| Hold W/A/S/D | panel hovered or focused, Idle | Move camera forward/left/back/right |
| Resize window/panel | — | Next frame renders at the new panel size |

## Startup without a capable GPU

The window and panels open normally. The Viewport panel shows: `Ray traced rendering is not
available: <reason per device>` (e.g. `AMD Radeon Graphics: integrated GPU`), the Stats panel
shows `GPU: none`. The application keeps running until closed.
