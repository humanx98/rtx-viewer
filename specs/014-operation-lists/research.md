# Research: Many Operations in One Call

## R1 All or nothing

| Way | Result |
|-----|--------|
| Undo the steps of the list one by one | needs the files of deleted meshes again; one build of the top level for each step |
| Check everything first, then run | the checks depend on what earlier entries do; a second implementation |
| **Run on the scene without the renderer, then pass on the difference** | chosen |

`Scene` holds geometry by pointer, so a copy of it is small. While a list runs, `SceneEditor` keeps the copy and tells the mirror
nothing. At the end it passes on the difference: new meshes, *all* visible instances in one call, removed meshes. On a failure
the copy is put back and the new steps leave the history. The geometry of a mesh that the list deletes lives until the end.

The renderer gets one new function, `setInstances`: both implementations had it inside already. So 400 entries are one build
of the top-level structure on every backend.

Camera and settings: the list remembers what they were. The settings that a list may change take effect at once and can
be set back at once.

## R2 Undo

A list only adds to the group of its message. Its changes have one description, so that `/undo` does not name 400 of them. Undo of a
group also collects changes of the scene that follow each other and passes them on together. Reading a deleted mesh again, camera and
settings end such a collection.

The history is shortened to 100 steps when a list has succeeded, not while it runs: a failed list must not cost old steps.

## R3 What cannot be in a list

| Operation | Decision |
|-----------|----------|
| Loading a mesh | allowed. The list runs until it needs a model, is taken back, the file is read, and it runs again from the beginning. Nothing has to be predicted, and frames go on meanwhile |
| Deleting a mesh, clearing | allowed, see R1 |
| Pause, VSync, frame path | allowed |
| Backend, GPUs | refused. They take several frames, so nothing after them could be between the same two frames |
| Saving a snapshot | refused. A file cannot be taken back, and the picture would show the state before the list |
| `take_snapshot` | refused for the same second reason |
| Undo | refused. It reaches over the beginning of the list |

They are refused before anything runs, so a wrong list costs no loading.

## R4 Format

The model writes every entry, so their length decides how long the user waits. One pair of the grid needs four entries.

| Entry | Characters of one placement |
|-------|------------|
| `{"tool":"set_position","instance":"cube_12","x":-9,"y":0,"z":4}` | 63 |
| **`["set_position","cube_12",-9,0,4]`** | 33 |
| `"set_position cube_12 -9 0 4"` | 29 |

**Decision**: the name of a tool and its values in the order of its parameters. The order comes from the schema of the tool, so the entry
becomes a normal call and there is one description, one parser and one set of checks. Text needs rules for quotes and spaces, which names
of objects contain, for a gain of four characters.

After an addition, the name of the mesh means the new instance (as in the batches of feature 011). The model does not have
to invent or guess a name: `["add_object","cube"],["set_position","cube",-9,0,4]`.

Two things that took 37 s for 1000 additions in a debug build, now under 1 s: the lowest free number of a new name is found in one pass over
all names, and a list does not look for other objects at the place of a new one, because it normally moves it next.

**Limit**: 1000 entries. At about 15 tokens each this is half of what Claude Code allows for one answer of the model (32 000).

## R5 Length of the answer

Claude Code cuts results over 25 000 tokens. The answers of the questions together may have 50 000 characters, the same as
`list_scene` already keeps to. The entries that did not fit are listed. Names that the viewer chose are grouped by mesh in the order of
their entries, and runs of numbers are joined: `cube_2 to cube_101`.

## R6 Permission to change

Until now `May change this scene` was the switch of the server itself: without it nothing could connect, not even to read. For
question lists without the permission, the server needs a second state. **Decision**: two switches, `May look at this scene` (the
server) and `May change this scene`. Switching on the second switches on the first, so the old way still needs one click.
`RTX_VIEWER_MCP=1` is both, as before; `RTX_VIEWER_MCP=read` is only the first.

## R7 Claude at the start

The choice was never remembered, so only the value at the start changes. The process, the check of the login and the server already
begin with the first message. The constitution demanded the local model as the default and is amended (2.7.0).
