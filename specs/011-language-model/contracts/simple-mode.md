# Contract: Question and Answer

## Question

The instructions are `prompts/simple_mode.txt`. The user turn has the names and the sentence:

```text
Models: cube, lucy, teapot
Scene:
- mesh cube: cube_1, cube_2
- mesh box: box_1 to box_40 (40 instances)
- mesh lucy: no instances
Message: Підніми чайник на 0,75
```

`Scene: empty` when there is nothing. `and N more` when not all names fit.

## Answer

`prompts/simple_mode_schema.json`: `{"operations": [...]}` with 1 to 16 entries.

| `op` | Fields | Text command |
|------|--------|--------------|
| `add` | `model`, `name` (may be empty) | `/add mesh` or `/add instance` |
| `delete_instance` | `instance` | `/delete instance` |
| `delete_mesh` | `mesh` | `/delete mesh` |
| `rename` | `object`, `name` | `/rename` |
| `move`, `set_position` | `instance`, `x`, `y`, `z` | `/move`, `/position` |
| `rotate`, `set_rotation` | the same | `/rotate`, `/rotation` |
| `scale_by`, `set_scale` | the same | `/resize`, `/scale` |
| `set_matrix` | `instance`, `rows` (12 numbers) | `/matrix` |
| `undo` | - | `/undo` |
| `list_scene`, `list_models` | - | `/list`, `/models` |
| `describe` | `object` | `/info` |
| `cannot` | `reason`: `unknown_object`, `unsupported`, `unclear` | - |

- `cannot` anywhere in the list: nothing is done.
- The name of a mesh as an instance: the instance of it that the same answer added last, else its only instance,
  else an error that lists its instances. The model does not have to choose, and so cannot choose wrong.
- Anything that does not follow the schema: nothing is done.
