# Research: The Whole Viewer Through the Chat

## R1 One history

`SceneEditor` has the history of the scene. Camera and settings belong to other modules.

**Decision**: the history stays there and can also hold steps of others. The editor keeps their earlier state without
looking into it (`recordOutside`); `SceneOperations` restores it before it drops the step. Order, groups and depth
then have one owner.
Alternative: a second list of steps in `SceneOperations`. Rejected: two lists have to be shortened and undone
in step, and `File → Open` records without `SceneOperations`.

**Depth**: 100 steps as the user counts them. Until now single changes were counted, so a clear of 101 meshes would
have pushed its own beginning out of the history. A step keeps no geometry, so long groups cost little.

**Clear** is one deletion for each mesh with a common title. Undo reads the files one after the other. When one is
missing, the meshes before it are back, and undo can be repeated for the rest. One combined step was
rejected: a single missing file would then keep all meshes away.

## R2 What a step of a setting contains

One change alters one thing: pause, VSync, renderer (backend *and* GPU together), viewport GPU, or the three choices of the frame
path together. A step holds the earlier value of this one thing.

- The frame path levels in effect follow from the choices, the GPUs and the self-check. The choices survive a
  backend switch, so bringing back the backend brings back the levels. They need no step of their own.
- All settings together in each step were rejected: a click on Pause during a backend switch is recorded first, and undoing
  the switch would then also undo the pause.

## R3 A setting that does not come back

Application code already restores the present renderer when a new one cannot be created. Undo reports the reason
and drops the step. Keeping it, as for a missing mesh file, would block all earlier steps for a GPU that is gone, and
nothing in them depends on it. In a message with several changes the others are still taken back.

## R4 Changes that take time

Backend and viewport GPU change between frames, after one frame with a note. The operation waits for it like for a
model that is loading, and the queue with it. Pause, VSync and frame path are immediate. VSync takes effect with
the next swapchain; `Viewport::vsync()` answers for the requested mode at once, because the modes of the surface are known.
A minimised window has no frames: the change is then made in the main loop.

## R5 Camera

Sources of confusion and the decision for each:

| Question | Decision | Reason |
|----------|----------|--------|
| "Orbit right" | the camera goes to its right (yaw grows) | matches "view from the right"; a drag moves the scene, so it is the opposite, and the README says so |
| Straight above | 89 degrees, no special case | at 90 degrees "up" is undefined; one degree is hardly visible |
| Put at a point straight above | exact position, target moved so that the pitch is 89 | the user gave the position |
| Put at the target | direction and distance stay | like walking there; refusing would make "to the centre" fail in the default view |
| Look at its own position | refused | no direction |
| "All of it visible" | corners of the bounding box against the four sides of the view, 10 % margin | a bounding sphere leaves long objects small |
| Closer without a number | 1.5 times | visible, not too much |
| Limits | distance 0.01 to 500 000, coordinates to 1 000 000 | rays end at 1 000 000 on every backend; there is no far plane |

`File → Open` resets the camera. This belongs to the same step as the model.

## R6 Hidden instances

The renderer is told only about visible instances: hiding removes one from it and showing adds it again. Both rebuild only
the top-level structure. No backend has to know the word, so they cannot differ, and a backend switch needs
only a filter. A mask for each instance was rejected: the same cost, new code in three backends.

## R7 Files of snapshots

The name is checked, not repaired: a repaired name is another one than the user will look for. Checked is the text
(separators, reserved characters and names, leading and trailing dots), on both platforms in the same way. The file is
opened with `std::ios::noreplace`, so that not even a file made in the same moment is overwritten.

## R8 Text in the input field

Speech is sent alone. Sending it together with a half-written text would send something that the user has not finished.

## R9 More operations for a small model

Written after the measurements: see [phrases.md](phrases.md).
