# Contract: `run_list`

Adds to the [tools of feature 012](../../012-claude-assistant/contracts/mcp-tools.md) and
[013](../../013-viewer-control/contracts/operations.md).

```json
{"entries": [["add_object", "cube"], ["set_position", "cube", -9, 0, 4], ["describe_object", "cube_2"]]}
```

- An entry is the name of a tool and its values in the order of its parameters. Optional values at the end can be left out, or be
  `null`. `set_matrix` has its 12 numbers one after the other.
- 1 to 1000 entries. Not possible: `undo`, `take_snapshot`, `save_snapshot`, `run_list`, and `change_setting` of `backend`, `gpu` and
  `viewport-gpu`.
- After `add_object` the name of the mesh means the new instance. A mesh with one instance stands for it, as in single calls.

**Success**

```json
{"entries": 5, "done": {"add_object": 2, "set_position": 2},
 "names_chosen": {"cube": ["cube_2", "cube_4 to cube_5"]},
 "notes": ["entry 4: nothing to change"],
 "answers": [{"entry": 5, "answer": {}}],
 "answers_left_out": [6, 7]}
```

| Member | Content |
|--------|---------|
| `done` | changes by tool |
| `names_chosen` | by mesh, in the order of the entries: names of new instances for which the entry had none; also of a mesh and its first instance when a model was loaded |
| `notes` | only when there are some: entries without effect, limits that were reached. At most 20 |
| `answers` | each as from the single tool, as things were at this entry |
| `answers_left_out` | entries whose answers did not fit into 50 000 characters; ask for them again |

**Failure**: `isError: true` and `Entry 7 (set_position) failed: <reason> Nothing of the list was done.`

**Without the permission to change**: a call that is not a question, or a list with one, is an error; nothing of it is done. This holds
only for other sessions.

## Environment and panel

| Name | Effect |
|------|--------|
| `RTX_VIEWER_ASSISTANT=local` | the local model is selected at the start; `claude` is the default |
| `RTX_VIEWER_MCP=read` | other sessions may read at the start; `1`: also change |
| `May look at this scene` | the server for other sessions is on |
| `May change this scene` | they may also change; switches the first on. Switching the first off switches this one off |
