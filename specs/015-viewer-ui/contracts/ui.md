# Contract: Appearance, Panel and Environment

Lengths are pixels at 100 %.

## Graphite

| Use | Colour |
|-----|--------|
| Window without a picture | `#0e0f12` |
| Panel, label over the picture | `#1e2026` |
| Buttons, fields, bubbles | `#2b2d35` |
| Borders, 1 px | `#3d3f48` |
| Text, secondary text | `#e8e8ec`, `#a0a2ad` |
| Selected mode, `Send`, switch on | `#f08a35`, text on it `#2a1705` |
| Switch off | `#4a4d59` |
| Errors, running recording | red |

Corner radius 8, panel 12. Panel width 256, margin 12. Rows are 9 apart.

## Panel

| Element | Behaviour |
|---------|-----------|
| `Chat`, `Controls` | the selected one is orange |
| Minus | collapses the panel to the button `Panel` at the top right |
| Label at the top left | FPS and trace time, or `Paused`; below it what runs in the background while the chat is not shown |
| Red box over the picture | an error; goes away after 15 s or with its cross, and stays under Messages |
| Grey box over the picture | what a click did when it cannot be seen otherwise, such as the name of a snapshot; 6 s |

## Environment variables

| Variable | Effect |
|----------|--------|
| `RTX_VIEWER_UI_SCALE` | 0.5 to 4 instead of the scaling of the display |
| `RTX_VIEWER_WINDOW` | size of the window at the start, `<width>x<height>` in pixels |
