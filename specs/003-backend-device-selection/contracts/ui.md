# Contract: User Interface additions

Everything from the UI contracts of features 001 and 002 stays except the replaced lines noted.

## Stats panel (top to bottom)

1. `SeparatorText("Renderer")`
   - Backend radio group (feature 002), unchanged.
   - `Device` label, then one radio button per device of the active backend's list, in
     enumeration order, label = device name; the device in use is selected. A device that is not
     selectable is disabled and followed on the same line by `(<reason>)` in dimmed text, with
     the reason as a tooltip.
   - Summary line: `Renderer: <backend name> on <device name>` (replaces `GPU: <device name>`),
     or `Renderer: none` in the "rendering not available" state.
2. `SeparatorText("Viewport")`
   - Backend radio group with the single entry `Vulkan`, selected and disabled (room for more
     entries later: same control as the renderer group).
   - `Device` label, then one radio button per presentable device: label = device name; a
     non-presentable device is disabled with `(<reason>)`.
   - Summary line: `Viewport: Vulkan on <device name>`.
3. `GPU trace time (avg 0.5 s): <x.xx> ms`, `FPS: <n>`, `Objects: <count>` (unchanged).
4. `Messages` area (unchanged).

## Interaction

| Action | Condition | Effect |
|--------|-----------|--------|
| Click a selectable, non-active renderer device | Idle | `UiActions::requestedRendererDevice`; app enters Switching with `{activeBackend, device}` |
| Click a non-active backend | Idle | as in 002; device = default rule (same physical GPU if selectable, else first selectable) |
| Click a presentable, non-active viewport device | Idle or NoDevice | `UiActions::requestedViewportDevice`; app enters RebuildingViewport |
| Click the active renderer device or viewport device | any | nothing |
| Any click in either section | Loading / Switching / RebuildingViewport | ignored (controls disabled) |

## Viewport overlays

- Switching to another renderer device: `Switching to <backend> on <device>…` (a backend switch
  keeps `Switching to <backend>…`).
- Rebuilding the viewport: `Rebuilding viewport on <device>…`, drawn on the frame in which the
  click happened; the window may then stall until the rebuild completes.

## Messages

- `Failed to switch to <backend> on <device>: <reason>` / `Failed to restore …` (002 wording
  extended with the device).
- `Failed to move the viewport to <device>: <reason>` — rebuild failed, previous device
  restored.
- `No device matches '<text>'`, `'<text>' matches several devices: <a>, <b>`,
  `<device> cannot be used for rendering: <reason>`, `<device> cannot present to the window:
  <reason>` — startup option problems; the default choice applies.
