# Feature Specification: Scene Operations and Text Commands

**Feature Branch**: `010-scene-commands` | **Created**: 2026-12-23 | **Status**: Implemented

**Input**: An editable scene, controlled by text commands in the Assistant chat. No object list
panel, no numeric fields: everything about the scene is asked and changed through the chat.

## User Scenarios & Testing

### User Story 1 - Look at the scene and change it by writing (Priority: P1)

The user types a command such as `/scale lucy 2` in the Assistant panel, sees the change in the
Viewport and a short answer in the chat.

**Why this priority**: it is the purpose of the feature; the later AI model uses the same operations.

**Independent Test**: start with `cube.obj`, run the reading and editing commands, compare the answers
with the picture.

**Acceptance Scenarios**:

1. **Given** a scene with `lucy`, **When** the user sends `/list`, **Then** the chat shows a table with
   id, name, triangle count and position of every object.
2. **Given** `lucy`, **When** the user sends `/info lucy`, **Then** the chat shows position, rotation,
   scale, the matrix as a 4x4 table, the bounding box in the scene, the size and the triangle count.
3. **Given** `lucy`, **When** the user sends `/scale lucy 2`, `/position lucy 1 0 0` or
   `/rotation lucy 0 90 0`, **Then** the picture changes accordingly and `/info lucy` reports exactly
   these values.
4. **Given** an object, **When** the user duplicates, renames or deletes it, **Then** the scene and
   the answers of later commands agree with it.
5. **Given** a wrong command, object or argument, **When** it is sent, **Then** nothing changes and the
   answer says what is wrong and what is possible.
6. **Given** a message without `/` at the start, **When** it is sent, **Then** it is a plain message.

---

### User Story 2 - Take a change back (Priority: P1)

**Why this priority**: commands are easy to mistype and later come from an AI model.

**Independent Test**: do every kind of change, then `/undo` until nothing is left.

**Acceptance Scenarios**:

1. **Given** a deleted object, **When** the user sends `/undo`, **Then** it is back with its id, name
   and placement.
2. **Given** several changes, **When** `/undo` is sent repeatedly, **Then** they are taken back in
   reverse order; afterwards the answer is that there is nothing to undo.

---

### User Story 3 - Add models by name (Priority: P2)

The user puts OBJ files into `assets/` and adds them with `/add dragon`.

**Why this priority**: File > Open already adds models; this one works by writing and later by voice.

**Independent Test**: put a file into `assets/`, then `/models` and `/add`.

**Acceptance Scenarios**:

1. **Given** `assets/dragon.obj`, **When** `/add dragon` is sent, **Then** the model is loaded without
   blocking the window and the chat reports the new object.
2. **Given** an empty `assets/`, **When** `/models` is sent, **Then** the samples `cornellpot`, `cube`
   and `lucy` are listed and no other test file is.
3. **Given** an unknown name, **When** `/add` is sent, **Then** the answer lists the available models.

### Edge Cases

- An edit while two frames are in flight, while paused, or while a model is loading.
- The last object is deleted; an operation without a usable GPU.
- Scale 0, a matrix that flattens the object, infinite or huge numbers, `1,5` with a decimal comma.
- A matrix with skew, a mirrored object.
- Names with spaces, names that differ only in case, a file whose name is a number.
- The backend fails to take the change (out of memory).
- The file of a deleted object was moved, damaged or replaced before `/undo`.

## Requirements

### Operations

- **FR-001**: The viewer MUST offer these operations: add a model by name, duplicate, delete, rename;
  set or change position, rotation and scale; set the whole matrix; undo; list the objects; describe
  one object; list the available models.
- **FR-002**: Operations MUST have structured arguments and structured results and MUST NOT depend on
  the text of a command. Finding objects and models, checking values and all other rules MUST be part
  of the operation.
- **FR-003**: An operation that fails MUST leave the scene, the picture and the undo history unchanged
  and MUST say why.
- **FR-004**: Every backend MUST show the same picture after the same operations. Switching backend or
  GPU afterwards MUST reproduce the edited scene.
- **FR-005**: Changing the placement of an object MUST NOT upload or rebuild its geometry.
- **FR-006**: An edit MUST NOT free or overwrite anything a frame in flight still uses.
- **FR-007**: While rendering is paused, an edit MUST show one new frame and rendering stays paused.
- **FR-008**: Operations sent while a model is loading or the backend is being switched MUST wait and
  then run in the order in which they were sent.

### Objects and values

- **FR-009**: Every object has an id that never changes and is never given to another object. `#3` MUST
  always mean the object with id 3.
- **FR-010**: Names are unique. A new object gets the file name without extension; if it is taken, a
  number is added (`lucy-2`). Renaming to a name that is taken is refused. Names are compared without
  regard to the case of the letters A-Z.
- **FR-011**: A name has 1 to 64 characters, is not a number, does not start with `#` and contains no
  double quotes or line breaks. A file whose name breaks these rules can still be loaded, see the
  assumptions.
- **FR-012**: Position is the place of the centre of the object's own bounding box in the scene.
  Rotation and scale act around this centre. An object that was just loaded has position 0 0 0,
  rotation 0 0 0 and scale 1 1 1: scale 1 is the size after loading (largest side 2 units).
- **FR-013**: Rotation is given in degrees as three angles around the fixed scene axes, applied in the
  order X, Y, Z; positive is counter-clockwise when looking against the axis. Y is up.
- **FR-014**: Changing instead of setting: a position is added, a scale is multiplied (along the
  object's own axes), a rotation is applied after the present one, around the scene axes.
- **FR-015**: Values that were set MUST be read back unchanged. After other changes, angles are chosen
  as small as possible.
- **FR-016**: The matrix is the complete instance matrix from the mesh's own coordinates to the scene,
  written row by row; its last row is 0 0 0 1.
- **FR-017**: For a matrix with skew, position is exact, rotation and scale MUST be reported as
  approximate. Changing position, rotation or scale keeps the skew; setting rotation or scale removes
  it, and the answer says so.
- **FR-018**: Refused are: values that are not finite, positions beyond 1 000 000, scales outside
  0.0001 to 10 000 (either sign), and matrices that flatten the object.
- **FR-019**: The description of an object MUST contain id, name, position, rotation, scale, matrix,
  triangle and vertex count, size, and the bounding box both in the scene (exact, of the transformed
  vertices) and in the mesh's own coordinates.

### Undo

- **FR-020**: Undo MUST cover every change of the scene: add (File > Open included), duplicate, delete,
  rename and every change of the placement. At least the last 100 changes can be taken back. It does
  not cover the camera, the settings and models given on the command line.
- **FR-021**: Undoing a delete MUST bring back the object with the same id, name and placement.
- **FR-030**: When no object of the scene uses a mesh any more, its main memory MUST be released. The undo
  history MUST keep only the object's own data and where the mesh came from, never the mesh.
- **FR-031**: Undoing a delete MUST read the model again from where it came from, without blocking the
  window, unless an object of the scene (such as a duplicate) still uses the same mesh. Operations sent
  meanwhile wait (FR-008).
- **FR-032**: When the model cannot be read again, the answer MUST name the full path, the scene stays
  unchanged and the undo entry is kept, so that `/undo` can be repeated once the file is back.
- **FR-033**: When the content of the file is no longer what was loaded, the object MUST come back with the
  new content and the same position, rotation and scale, and the answer MUST say so.

### Commands

- **FR-022**: A message that starts with `/` is a command and is answered in the chat. Other messages
  stay plain messages without an answer. No AI model is involved.
- **FR-023**: Commands are listed in [contracts/commands.md](contracts/commands.md); `/help` shows them.
- **FR-024**: Names with spaces are written in double quotes. Numbers use a decimal point; a comma
  is refused with a hint.
- **FR-025**: Unknown commands, objects and models and wrong arguments MUST get an answer that names the
  problem and the possibilities. A matrix MUST be shown as a 4x4 table.

### Models

- **FR-026**: `/add` MUST find OBJ files in `assets/` in the project folder, or in the folder named by
  `RTX_VIEWER_ASSETS`, by their name without extension and without regard to case.
- **FR-027**: `lucy`, `cube` and `cornellpot` MUST be available from the test data without a copy. No other
  test file may be offered. A file in `assets/` with the same name takes precedence.
- **FR-028**: Files in `assets/` MUST be ignored by git.
- **FR-029**: File > Open MUST keep working. `/add` leaves the camera where it is; File > Open resets it
  as before.

Out of scope: an AI model, primitives, matching sizes, placing on each other, aligning, camera and
application commands, selecting by click, materials, other file formats, a file picker opened from the
chat, redo, saving the scene.

## Success Criteria

- **SC-001**: Every command works on all three backends without validation messages, and the pictures
  after the same commands agree within the tolerance used so far (99.9 % of pixels within 2/255).
- **SC-002**: Moving `lucy` (about 450 000 triangles) takes less than 5 ms on every backend, and the
  same for a small object.
- **SC-003**: Undoing all changes gives the same picture as before them, bit for bit on one backend.
- **SC-005**: After deleting `lucy` the memory of the process drops by at least the size of the mesh (8 MB),
  and the drop repeats for every further copy loaded on its own.
- **SC-004**: A user who knows only `/help` can add, move and delete an object without other help.

## Assumptions

- Sub-folders of `assets/` are not searched.
- Loaded files: double quotes in a file name become single quotes in the object name. An object whose
  name is a number is found by it (`3`) unless it looks like an id (`#3`); a number that is no name is
  taken as an id.
- A deleted object depends on its file: while the file is missing, neither the delete nor any change before
  it can be taken back. This is the price of FR-030, chosen by the user on 2026-12-23.
- A duplicate is placed exactly where the original is; the user moves it.
