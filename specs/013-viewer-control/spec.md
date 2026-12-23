# Feature Specification: The Whole Viewer Through the Chat

**Feature Branch**: `013-viewer-control` | **Created**: 2026-12-23 | **Status**: Draft

**Input**: The camera and all settings can be read and changed through the chat, undo covers everything the user
changed, and a few more operations: clear the scene, hide and show, save a snapshot, send speech at once.

**Terms**: *mesh*, *instance*, *object* as in [feature 010](../010-scene-commands/spec.md). *Chat*: a `/` command, a
sentence to the local model ([011](../011-language-model/spec.md)) or a message to Claude, also from another
session ([012](../012-claude-assistant/spec.md)). *Setting*: what the Stats panel can change. *Target*: the point
the camera looks at and orbits around.

## User Scenarios & Testing

### User Story 1 - Take anything back (Priority: P1)

The user removes an object, turns the camera, switches VSync off and moves the view with the mouse. `/undo` takes
these back one after the other, newest first, and says each time what it was.

**Why this priority**: once the chat can change everything, a misunderstood sentence can too.

**Independent Test**: do the four things above, send `/undo` four times, compare scene, camera and settings.

**Acceptance Scenarios**:

1. **Given** one message that added an object, turned the camera and switched VSync off, **When** `/undo` is sent
   once, **Then** all three are as before.
2. **Given** several drags and WASD movements in a row, **When** `/undo` is sent once, **Then** the camera is
   where it stood before the first of them.
3. **Given** a camera command and then a drag, **When** `/undo` is sent, **Then** only the drag is taken back.
4. **Given** a click on a setting in the Stats panel, **When** `/undo` is sent, **Then** the setting is as before.
5. **Given** a backend switch after which other frame path levels are in effect, **When** `/undo` is sent once,
   **Then** backend, GPU and frame path are as before.

### User Story 2 - Change the settings by asking (Priority: P1)

"Вимкни вертикальну синхронізацію", "Перейди на HIPRT", "Постав на паузу", "Які зараз налаштування?"

**Acceptance Scenarios**:

1. **Given** any state, **When** the settings are asked for, **Then** the chat shows each one with its value, the
   possible values and why something is not possible, and also frame rate and trace time.
2. **Given** a change through the chat, **When** it is done, **Then** the Stats panel shows it, and the other way round.
3. **Given** a value that is not possible, such as the integrated GPU for rendering, **When** it is asked for,
   **Then** nothing changes and the answer has the reason.
4. **Given** rendering is paused, **When** the scene, the camera, the renderer or the viewport GPU changes, **Then** one new
   picture is traced and it stays paused.

### User Story 3 - Move the camera by asking (Priority: P1)

"Покажи вид зверху", "Обійди справа на 30 градусів", "Підійди ближче", "Покажи Люсі повністю".

**Acceptance Scenarios**:

1. **Given** any camera, **When** a fixed view is asked for, **Then** the camera looks at the same target from the
   same distance along that axis.
2. **Given** an object anywhere, of any size, **When** it is framed, **Then** all of it is inside the Viewport.
3. **Given** a point, **When** the camera is put there, **Then** it is exactly there and looks at the same target.

### User Story 4 - Clear, hide, show (Priority: P2)

**Acceptance Scenarios**:

1. **Given** three meshes, **When** the scene is cleared, **Then** it is empty, camera and settings are the same,
   and one `/undo` brings back all meshes, instances, names and places.
2. **Given** a hidden instance, **When** `/list` is sent, **Then** it is marked; shown again, it is where it was, with every
   change that was made meanwhile.
3. **Given** the sentence "Видали куб", **When** it is sent, **Then** never more than the cube is deleted.

### User Story 5 - Keep a picture (Priority: P2)

**Acceptance Scenarios**:

1. **Given** a scene, **When** a snapshot is asked for, **Then** a PNG with the scene only is in `snapshots/` and the
   answer has its full path.
2. **Given** a name that exists, **When** it is used again, **Then** both files exist.
3. **Given** a name such as `../x` or `C:\x`, **When** it is used by anyone, **Then** nothing is written.

### User Story 6 - Speak without pressing Send (Priority: P3)

**Acceptance Scenarios**:

1. **Given** the switch is on, **When** the button is released, **Then** the recognised speech is sent.
2. **Given** a new start, **Then** the switch is off.

### Edge Cases

- The camera is put at the target, asked to look at its own position, or put straight above the target.
- An operation loads a model while the user drags; a setting is clicked while Claude works.
- Undo of a backend or GPU that does not start any more; of a clear when one file is missing.
- A mesh with some or all instances hidden is framed, deleted, cleared, or comes back with undo.
- More than 100 changes; a clear of more than 100 meshes.
- The window is minimised, or no GPU can render, when a setting, a frame or a snapshot is asked for.
- Speech is recognised while an earlier message is still worked on, or while the input field has text.

## Requirements

### Undo

- **FR-001**: Undo MUST take back the newest change of scene, camera or setting that the user made, by chat, mouse,
  keyboard, Stats panel or `File → Open`. Reading, saving a snapshot and settings of the Assistant are no changes.
- **FR-002**: Everything one message changed MUST be one step, also when scene, camera and settings are mixed. When
  the user changes something by hand while a message is worked on, the parts before and after are separate steps
  (as in 012, FR-008).
- **FR-003**: Movements by mouse and keyboard with no other change between them MUST be one step, however long the user
  rests in between. A camera operation of the chat is always a step of its own. After an undo a new movement is a
  new step.
- **FR-004**: One click on a setting MUST be one step. Asking for the value that is set already is no step.
- **FR-005**: The answer MUST say what was taken back, and how many steps are left.
- **FR-006**: The history MUST hold 100 steps. A message counts as one, whatever it contains; so does a clear.
- **FR-007**: A setting that cannot be brought back MUST be reported with the reason, stay as it is, and be dropped from the
  history, so that earlier changes can still be taken back. A deleted mesh whose file is missing blocks undo as
  in 010, because earlier changes of the scene depend on it.

### Settings

- **FR-008**: The chat MUST show and change: pause, VSync, renderer backend, renderer GPU, viewport GPU, shared frame
  buffer, shared semaphore, frames in flight. Values are what is in effect.
- **FR-009**: The result MUST be reported when the change is finished, and a failure with what is in use now.
- **FR-010**: A GPU MUST be found by a unique part of its name, or as "discrete" or "integrated".
- **FR-011**: Changing the backend keeps the physical GPU when it can be used, as in the Stats panel.
- **FR-012**: The settings MUST also work while the window is minimised, except the viewport GPU: the window has no area then, so
  neither the new GPU nor the old one could present. It is refused with this reason; undo keeps the step for later.

### Camera

- **FR-013**: The chat MUST show position, target, distance and both angles.
- **FR-014**: It MUST be able to: put the camera at a point (same target), look at a point (same position), orbit by angles,
  multiply or divide the distance, take six fixed views, frame an object, reset. The field of view is fixed.
- **FR-015**: Orbiting right moves the *camera* to its right, up moves it up. From the front, 90 degrees to the right
  is the view from the right. A drag does the opposite, because it moves the *scene* with the mouse.
- **FR-016**: The pitch stays within 89 degrees. The views from above and below use 89 degrees, with the front of the scene at the
  lower (from below: upper) edge. Where more is asked for, the position is exact, the direction is at most 1 degree off,
  and the answer says so.
- **FR-017**: Put at its target, the camera keeps direction and distance, so the target moves ahead of it. Looking at
  its own position is refused.
- **FR-018**: Framing keeps the direction. A mesh stands for all its visible instances. A hidden instance can be framed by
  its name; the answer says that it is hidden.
- **FR-019**: Mouse and keyboard MUST NOT move the camera while an operation runs, also while it loads a model. The chat
  MAY move it while rendering is paused.

### Scene

- **FR-020**: Clear MUST remove all meshes and instances, hidden ones too, and nothing else.
- **FR-021**: Hiding MUST take an instance out of the image without unloading or moving it. Hidden instances can be
  changed like others, and stay hidden through undo, a backend switch and reading the mesh again.

### Snapshot

- **FR-022**: The picture MUST have the size of the Viewport and show the scene only. It MUST also work while paused or
  minimised, and not count in the statistics.
- **FR-023**: Without a name it is called after date and time. A name may have letters of any alphabet; names
  with path separators, `..`, characters or names that Windows reserves, or over 100 characters MUST be refused.
- **FR-024**: No file may ever be overwritten: `_2`, `_3` ... is added. Undo does not delete a snapshot.

### Speech

- **FR-025**: A switch in the Assistant panel, off at every start, MUST send recognised speech as a message of its own when the button
  is released. Text in the input field stays there, untouched and not sent.
- **FR-026**: When it cannot be sent (a message is worked on), or when the recording ended in another way (window lost the
  focus, length limit), the speech MUST go to the input field.

### Callers

- **FR-027**: Every operation MUST be available as a command, to the local model and to Claude.
- **FR-028**: The local model MUST NOT clear the scene when an ordinary delete is asked for.

## Success Criteria

- **SC-001**: The phrases of 011 have no lower score than before with the new list of operations, and no wrong
  delete.
- **SC-002**: At least 80 % of new phrases, written before the instructions were changed, are right; none clears by mistake.
- **SC-003**: Every operation was run in the application by command, sentence and Claude.
- **SC-004**: Changing and undoing backend and GPU gives no validation message on any backend, also while paused.

## Assumptions and Scope

- Rejected by the owner: matching sizes, placing one object on another, aligning in a row, undo of a chosen object.
- Not included: settings of the Assistant (model, voice, language, who answers), redo, saving the scene, several
  cameras.
- Linux is implemented but cannot be tested on this machine.
