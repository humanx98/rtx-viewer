# Contract: Text Commands

A command is a message that starts with `/`. The command word is not case-sensitive. Arguments are
separated by spaces; an argument with spaces is written in double quotes: `/info "my model"`.
`<object>` is a name or an id such as `#3`.

| Command | Effect |
|---------|--------|
| `/help [command]` | List the commands, or explain one |
| `/list` | Objects: id, name, triangles, position |
| `/info <object>` | Position, rotation, scale, matrix, box in the scene, size, triangles |
| `/bounds <object> [mesh]` | Bounding box and size in the scene, or in the mesh's own coordinates |
| `/matrix <object>` | Show the matrix as a 4x4 table |
| `/matrix <object> <16 numbers>` | Set the matrix, row by row; 12 numbers leave out the last row |
| `/position <object> <x> <y> <z>` | Put the centre of the object there |
| `/move <object> <x> <y> <z>` | Move by this distance |
| `/rotation <object> <x> <y> <z>` | Set the rotation in degrees (X, then Y, then Z) |
| `/rotate <object> <x> <y> <z>` | Rotate further by these angles |
| `/scale <object> <factor>` or `<x> <y> <z>` | Set the scale; 1 is the size after loading |
| `/resize <object> <factor>` or `<x> <y> <z>` | Multiply the present scale |
| `/models` | Models that can be added |
| `/add <model> [name]` | Add a model |
| `/duplicate <object> [name]` | Copy an object, at the same place |
| `/rename <object> <name>` | Rename an object |
| `/delete <object>` | Delete an object |
| `/undo` | Take the last change back; a deleted object is read from its file again |

## Answers

- Success: one line with the object and its new value, for example `lucy (#1): scale 2 2 2`.
- Failure: one or two lines in the error colour, with the possibilities: known objects, available
  models, or the usage of the command.
- Numbers have up to six significant digits.

## Files and environment

| Name | Meaning |
|------|---------|
| `assets/` | OBJ files of the user; ignored by git, except its `README.md` |
| `RTX_VIEWER_ASSETS` | another folder instead of `assets/` |
| `RTX_VIEWER_COMMANDS` | commands separated by `;`, run after the models of the command line; answers are logged |
