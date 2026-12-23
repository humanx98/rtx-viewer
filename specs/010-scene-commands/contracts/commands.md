# Contract: Text Commands

A command is a message that starts with `/`. The command word is not case-sensitive. Arguments are
separated by spaces; an argument with spaces is written in double quotes: `/info "my model"`.
A *mesh* is loaded geometry, an *instance* one appearance of it. `<mesh>`, `<instance>` and `<object>` (either)
are a name or an id such as `#3`.

| Command | Effect |
|---------|--------|
| `/help [command]` | List the commands, or explain one |
| `/list` | Meshes with id, name, triangles and number of instances; below each its instances with id, name, position |
| `/info <object>` | Mesh: file, triangles, vertices, box and size in its own coordinates, instances. Instance: mesh, position, rotation, scale, matrix, box in the scene, size, triangles |
| `/bounds <object>` | Bounding box and size: of an instance in the scene, of a mesh in its own coordinates |
| `/matrix <instance>` | Show the matrix as a 4x4 table |
| `/matrix <instance> <16 numbers>` | Set the matrix, row by row; 12 numbers leave out the last row |
| `/position <instance> <x> <y> <z>` | Put the centre of the instance there |
| `/move <instance> <x> <y> <z>` | Move by this distance |
| `/rotation <instance> <x> <y> <z>` | Set the rotation in degrees (X, then Y, then Z) |
| `/rotate <instance> <x> <y> <z>` | Rotate further by these angles |
| `/scale <instance> <factor>` or `<x> <y> <z>` | Set the scale; 1 is the size after loading |
| `/resize <instance> <factor>` or `<x> <y> <z>` | Multiply the present scale |
| `/models` | Models that can be loaded |
| `/add mesh <model> [name]` | Load a model; it appears as the first instance |
| `/add instance <mesh> [name]` | Add another instance of a loaded mesh |
| `/rename <object> <name>` | Rename a mesh or an instance; the instances of a mesh keep their names |
| `/delete instance <instance>` | Delete one instance; the mesh stays loaded |
| `/delete mesh <mesh>` | Delete a mesh and all its instances, and free the memory |
| `/undo` | Take the last change back; a deleted mesh is read from its file again |

`/add <name>` and `/delete <name>` change nothing and explain the two forms.

## Answers

- Success: one line with the instance and its new value, for example `lucy_1 (#2): scale 2 2 2`.
- A new instance at the position of others: a second line names them.
- Failure: one or two lines in the error colour, with the possibilities: known meshes or instances, available
  models, or the usage of the command.
- Numbers have up to six significant digits.

## Files and environment

| Name | Meaning |
|------|---------|
| `assets/` | OBJ files of the user; ignored by git, except its `README.md` |
| `RTX_VIEWER_ASSETS` | another folder instead of `assets/` |
| `RTX_VIEWER_COMMANDS` | commands separated by `;`, run after the models of the command line; answers are logged |
