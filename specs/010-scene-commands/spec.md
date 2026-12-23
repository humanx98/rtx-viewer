# Feature Specification: Scene Operations and Text Commands

**Feature Branch**: `010-scene-commands` | **Created**: 2026-12-23 | **Status**: Implemented

**Input**: An editable scene, controlled by text commands in the Assistant chat. No object list
panel, no numeric fields: everything about the scene is asked and changed through the chat.

**Terms**: a *mesh* is the loaded geometry of a model. An *instance* is one appearance of a mesh in the
scene, with its own position, rotation and scale. "Object" means either.

## User Scenarios & Testing

### User Story 1 - Look at the scene and change it by writing (Priority: P1)

The user types a command such as `/scale lucy_1 2` in the Assistant panel, sees the change in the
Viewport and a short answer in the chat.

**Why this priority**: it is the purpose of the feature; the later AI model uses the same operations.

**Independent Test**: start with `cube.obj`, run the reading and editing commands, compare the answers
with the picture.

**Acceptance Scenarios**:

1. **Given** two instances of `lucy`, **When** the user sends `/list`, **Then** the chat shows the mesh with
   id, name and triangle count, and below it its instances with id, name and position.
2. **Given** `lucy_1`, **When** the user sends `/info lucy_1`, **Then** the chat shows its mesh, position,
   rotation, scale, the matrix as a 4x4 table, the bounding box in the scene, the size and the triangle count.
3. **Given** `lucy_1`, **When** the user sends `/scale lucy_1 2`, `/position lucy_1 1 0 0` or
   `/rotation lucy_1 0 90 0`, **Then** the picture changes accordingly, `/info lucy_1` reports exactly these
   values, and no other instance changes.
4. **Given** a mesh, **When** the user adds, renames or deletes instances, **Then** the scene and the answers
   of later commands agree with it; the mesh stays loaded also without instances.
5. **Given** a wrong command, object or argument, **When** it is sent, **Then** nothing changes and the
   answer says what is wrong and what is possible.
6. **Given** a message without `/` at the start, **When** it is sent, **Then** it is a plain message.

---

### User Story 2 - Take a change back (Priority: P1)

**Why this priority**: commands are easy to mistype and later come from an AI model.

**Independent Test**: do every kind of change, then `/undo` until nothing is left.

**Acceptance Scenarios**:

1. **Given** a deleted mesh with three instances, **When** the user sends `/undo` once, **Then** the mesh and
   all three are back with their ids, names and placements.
2. **Given** several changes, **When** `/undo` is sent repeatedly, **Then** they are taken back in
   reverse order; afterwards the answer is that there is nothing to undo.

---

### User Story 3 - Add models by name (Priority: P2)

The user puts OBJ files into `assets/` and adds them with `/add mesh dragon`.

**Why this priority**: File > Open already adds models; this one works by writing and later by voice.

**Independent Test**: put a file into `assets/`, then `/models` and `/add`.

**Acceptance Scenarios**:

1. **Given** `assets/dragon.obj`, **When** `/add mesh dragon` is sent, **Then** the model is loaded without
   blocking the window and the chat reports the mesh `dragon` and its instance `dragon_1`.
2. **Given** an empty `assets/`, **When** `/models` is sent, **Then** the samples `cornellpot`, `cube`
   and `lucy` are listed and no other test file is.
3. **Given** an unknown name, **When** `/add mesh` is sent, **Then** the answer lists the available models.
4. **Given** the loaded `lucy`, **When** `/add instance lucy` is sent, **Then** `lucy_2` appears without reading
   the file and without another copy of the geometry in main or video memory.

### Edge Cases

- An edit while two frames are in flight, while paused, or while a model is loading.
- A mesh without instances when the backend is switched; two files with the same name in different folders.
- The last instance is deleted; an operation without a usable GPU.
- Scale 0, a matrix that flattens the object, infinite or huge numbers, `1,5` with a decimal comma.
- A matrix with skew, a mirrored object.
- Names with spaces, names that differ only in case, a file whose name is a number.
- The backend fails to take the change (out of memory).
- The file of a deleted mesh was moved, damaged or replaced before `/undo`.

## Requirements

### Operations

- **FR-001**: The viewer MUST offer these operations: load a mesh by the name of its model, add an instance
  of a mesh, delete an instance, delete a mesh, rename either; set or change position, rotation and scale
  of an instance; set its whole matrix; undo; list the scene; describe one mesh or instance; list the
  available models.
- **FR-002**: Operations MUST have structured arguments and structured results and MUST NOT depend on
  the text of a command. Finding objects and models, checking values and all other rules MUST be part
  of the operation.
- **FR-003**: An operation that fails MUST leave the scene, the picture and the undo history unchanged
  and MUST say why.
- **FR-004**: Every backend MUST show the same picture after the same operations. Switching backend or
  GPU afterwards MUST reproduce the edited scene.
- **FR-005**: Changing the placement of an instance, adding one or deleting one MUST NOT upload or rebuild
  geometry. A mesh exists once in main memory and once in the active renderer.
- **FR-006**: An edit MUST NOT free or overwrite anything a frame in flight still uses.
- **FR-007**: While rendering is paused, an edit MUST show one new frame and rendering stays paused.
- **FR-008**: Operations sent while a model is loading or the backend is being switched MUST wait and
  then run in the order in which they were sent.

### Objects and values

- **FR-009**: Every mesh and every instance has an id that never changes and is never given to another one.
  They are numbered together: `#3` MUST always mean the one mesh or instance with id 3.
- **FR-010**: Names are unique among meshes and instances together. A mesh gets the file name without
  extension; if it is taken, for example by another file with the same name, a number is added (`lucy-2`). An
  instance gets the name of its mesh, `_` and the lowest free number: `lucy_1`, `lucy_2`, `lucy-2_1`. Both can
  be given another name when they are added. Renaming a mesh leaves the names of its instances alone. Renaming to a name that is taken is refused. Names are compared without
  regard to the case of the letters A-Z.
- **FR-011**: A name has 1 to 64 characters, is not a number, does not start with `#` and contains no
  double quotes or line breaks. A file whose name breaks these rules can still be loaded, see the
  assumptions.
- **FR-012**: Position is the place of the centre of the mesh's own bounding box in the scene.
  Rotation and scale act around this centre. A new instance has position 0 0 0,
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
- **FR-019**: The description of an instance MUST contain id, name, its mesh, position, rotation, scale,
  matrix, triangle and vertex count, size and the bounding box in the scene (exact, of the transformed
  vertices). The description of a mesh MUST contain id, name, where it came from, triangle and vertex count,
  size and bounding box in its own coordinates, and its instances.

### Undo

- **FR-020**: Undo MUST cover every change of the scene: adding a mesh (File > Open included; one step with its
  first instance), adding an instance, both kinds of delete, rename and every change of the placement. At
  least the last 100 changes can be taken back. It does not cover the camera, the settings and models given on
  the command line. Undoing the adding of a mesh unloads it.
- **FR-021**: Undoing a delete MUST bring back what was deleted with the same ids, names and placements: one
  instance, or a mesh with all its instances in one step.
- **FR-030**: When a mesh is deleted, its main and video memory MUST be released. The undo history MUST keep
  only names, ids, placements and where the mesh came from, never the mesh.
- **FR-031**: Undoing the delete of a mesh MUST read the model again from where it came from, without
  blocking the window. Operations sent meanwhile wait (FR-008). Undoing the delete of an instance reads nothing.
- **FR-032**: When the model cannot be read again, the answer MUST name the full path, the scene stays
  unchanged and the undo entry is kept, so that `/undo` can be repeated once the file is back.
- **FR-033**: When the content of the file is no longer what was loaded, the mesh MUST come back with the
  new content and its instances with the same position, rotation and scale, and the answer MUST say so.

### Meshes and instances

- **FR-034**: Loading a mesh creates its first instance.
- **FR-035**: Deleting an instance MUST leave the mesh loaded, also when it was the last instance. Deleting a
  mesh deletes all its instances. Switching the backend or the GPU keeps meshes without instances.
- **FR-036**: A new instance is at the initial placement (FR-012). When other instances have the same
  position, the result and the answer MUST name them.
- **FR-037**: Loading a model that is already loaded MUST NOT read it again and changes nothing; the answer names
  the mesh and how to add an instance. The same model means the same file, however its path is written.
- **FR-038**: File > Open and the models of the command line load a mesh with its first instance. A file that is
  already loaded gets another instance instead.
- **FR-039**: An operation on instances that is given a mesh, or the other way round, MUST change nothing and MUST
  name the instances of this mesh, or the mesh of this instance.
- **FR-040**: `/add <name>` and `/delete <name>` without `mesh` or `instance` MUST change nothing and explain
  both forms, so that nothing larger than intended is deleted.

### Commands

- **FR-022**: A message that starts with `/` is a command and is answered in the chat. Other messages
  stay plain messages without an answer. No AI model is involved.
- **FR-023**: Commands are listed in [contracts/commands.md](contracts/commands.md); `/help` shows them.
- **FR-024**: Names with spaces are written in double quotes. Numbers use a decimal point; a comma
  is refused with a hint.
- **FR-025**: Unknown commands, objects and models and wrong arguments MUST get an answer that names the
  problem and the possibilities. A matrix MUST be shown as a 4x4 table.

### Models

- **FR-026**: `/add mesh` MUST find OBJ files in `assets/` in the project folder, or in the folder named by
  `RTX_VIEWER_ASSETS`, by their name without extension and without regard to case.
- **FR-027**: `lucy`, `cube` and `cornellpot` MUST be available from the test data without a copy. No other
  test file may be offered. A file in `assets/` with the same name takes precedence.
- **FR-028**: Files in `assets/` MUST be ignored by git.
- **FR-029**: File > Open MUST keep working. `/add mesh` leaves the camera where it is; File > Open resets it
  as before.

Out of scope: an AI model, primitives, matching sizes, placing on each other, aligning, camera and
application commands, deleting several instances at once, selecting by click, materials, other file formats, a file picker opened from the
chat, redo, saving the scene.

## Success Criteria

- **SC-001**: Every command works on all three backends without validation messages, and the pictures
  after the same commands agree within the tolerance used so far (99.9 % of pixels within 2/255).
- **SC-006**: Nine more instances of `lucy` need less than 1 MB of video memory together and less than 5 ms each.
- **SC-002**: Moving an instance of `lucy` (about 450 000 triangles) takes less than 5 ms on every backend, and the
  same for a small object.
- **SC-003**: Undoing all changes gives the same picture as before them, bit for bit on one backend.
- **SC-005**: After deleting the mesh `lucy` the memory of the process drops by at least the size of the mesh (8 MB),
  and its video memory is released.
- **SC-004**: A user who knows only `/help` can add, move and delete a model without other help.

## Assumptions

- Sub-folders of `assets/` are not searched.
- Loaded files: double quotes in a file name become single quotes in the object name. A mesh whose
  name is a number is found by it (`3`) unless it looks like an id (`#3`); a number that is no name is
  taken as an id.
- A deleted mesh depends on its file: while the file is missing, neither the delete nor any change before
  it can be taken back. This is the price of FR-030, chosen by the user on 2026-12-23.
- A new instance is placed where the model appeared first, not where another instance is; to copy a placement
  the user reads and sets the matrix.
