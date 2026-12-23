# Contract: Commands, Local Model, MCP Tools

They add to [commands of 010](../../010-scene-commands/contracts/commands.md), the
[schema of 011](../../011-language-model/contracts/simple-mode.md) and the
[tools of 012](../../012-claude-assistant/contracts/mcp-tools.md).

| Command | Effect | Local model | MCP tool |
|---------|--------|-------------|----------|
| `/clear` | Remove all meshes and instances | `clear_scene` | `clear_scene` |
| `/hide <instance>`, `/show <instance>` | Take it out of the image, bring it back | `hide`, `show` | `set_visible` |
| `/snapshot [name]` | Save the Viewport as PNG in `snapshots/` | `save_snapshot` | `save_snapshot` |
| `/settings` | All settings, frame rate, trace time | `show_settings` | `get_settings` |
| `/set <setting> <value>` | Change one | `set_vsync`, `set_backend`, `set_gpu`, `set_frame_path` | `change_setting` |
| `/pause`, `/resume` | The same as `/set pause on`, `off` | `pause`, `resume` | `change_setting` |
| `/camera` | Position, target, distance, angles | `show_camera` | `get_camera` |
| `/camera position <x> <y> <z>` | Put it there; it looks at the same target | `camera_position` | `place_camera` |
| `/camera look <x> <y> <z>` | Look at this point from where it is | `camera_look_at` | `look_at` |
| `/camera orbit <right> [up]` | Go around the target, in degrees; negative: left, down | `camera_orbit` | `orbit_camera` |
| `/camera closer [factor]`, `farther [factor]` | Divide or multiply the distance; 1.5 without a number | `camera_closer`, `camera_farther` | `change_distance` |
| `/camera front`, `back`, `left`, `right`, `top`, `bottom` | View from this side | `camera_view` | `view_from` |
| `/camera frame <object>` | Show all of it, from the same direction | `camera_frame` | `frame_object` |
| `/camera reset` | The view of the start | `camera_reset` | `reset_camera` |
| `/undo` | Take the last change back: scene, camera or setting | `undo` | `undo` |

- `<setting>` and its values are in [data-model.md](../data-model.md). A GPU is given by a unique part of its name, or as
  `discrete` or `integrated`.
- Fixed views: front is +Z, right is +X, top is +Y.
- The names for the local model can still change with the measurements; the schema is
  `prompts/simple_mode_schema.json`.
- `take_snapshot` of 012 stays: it lets Claude look and saves nothing.

## Answers

- A change: one line with the new state, `VSync: off`, `Camera at 0 0 5, looking at 0 0 0, distance 5`.
- No change: `VSync is on already`.
- Undo: `Undone: camera movement (4 more)`; several: `Undone 3 changes: ..., ... (4 more)`. What could not be brought back
  follows on a line of its own.
- `/list` has `hidden` in the row of a hidden instance.

## Panel

`Send speech at once` is a checkbox under the buttons, off at every start.
