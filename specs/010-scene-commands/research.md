# Research and Decisions: Scene Operations and Text Commands

## R1. Where the operations live

- **Decision**: a new CPU-only module `src/operations`. `Operation` is a `std::variant` of plain
  argument structs, `Outcome` a variant of plain result structs. `SceneOperations` queues and runs
  them. Text commands (`src/assistant/commands.*`) turn text into an `Operation`, and
  `src/assistant/replies.*` turns an `Outcome` into text and tables.
- **Rationale**: feature 011 needs exactly this pair to describe tools to a language model. References
  to objects are text in the arguments (`"lucy"`, `"#3"`), because a model writes them as well;
  resolving them is therefore part of the operation and not of the parser.
- Below it, `scene::SceneEditor` is the synchronous part: scene, undo history, and the mirror of every
  change in the active renderer. File > Open and the command line use it directly.
- **Alternative**: methods called straight from the parser. Rejected: the same checks would be written
  twice for feature 011.

## R2. Loading takes time

- **Decision**: operations are asynchronous for the caller: `submit(operation, callback)`. `/add`
  starts the existing worker-thread load; the queue stands still until it is finished. The queue also
  waits while the application loads or switches the backend.
- **Rationale**: `/add dragon` followed at once by `/scale dragon 2` works, without a command ever
  being refused because of bad timing.

## R3. What position, rotation and scale mean

- **Decision**: `matrix = T(position) * R * S * N`, where `N` is the normalisation matrix of the mesh
  (centre to the origin, largest side 2). See FR-012.
- **Rationale**: the plain decomposition of the instance matrix gives numbers that nobody can use: a
  freshly loaded `lucy` would have a scale like 0.001 and a position far from 0, `/scale lucy 2` would
  make it a thousand times larger, and a rotation would swing it around the origin of the file. With
  `N` taken out, a new object is at 0 with scale 1, and rotation happens in place.
- The whole matrix is still shown and set as it is, including `N`, because it is what the backends get.
- `N` is computed from the mesh bounds, so nothing more has to be stored.

## R4. Reading the values back

- **Decision**: an object keeps the position, rotation and scale that were set, next to the matrix.
  Only a matrix set as a whole and a rotation that was applied on top of another are split again.
- **Rationale**: the split is not unique. `0 120 0` could come back as `180 60 180`. Of the two
  possible triples the one with the smaller sum of absolute angles is taken; at 90 degrees around Y
  (gimbal lock) the angle around Z is set to 0.
- **Skew**: the matrix is split with Gram-Schmidt on its columns. It counts as clean when the matrix
  composed again from the three values differs by less than 1e-4 of the scale. Otherwise the
  values are marked approximate (FR-017). A mirrored matrix gets a negative scale along X.

## R5. Unique names and ids instead of ambiguous ones

- **Decision**: names never repeat (FR-010).
- **Rationale**: with repeated names every command needs a question or a rule for "which one", and a
  language model would have to handle it as well. A number at the end is what users know from other
  programs. The id is the stable alternative.
- Meshes and instances share one set of names and one series of ids. `/info lucy`, `/rename lucy x` and `#3`
  then need no word that says which kind is meant, and a wrong kind can be answered precisely (FR-039).
- The number of an instance is the lowest free one, so it needs no counter that undo would have to restore. The
  underscore of instances and the hyphen of meshes keep `lucy-2` (another file) and `lucy_2` apart.
- Renaming a mesh does not rename its instances: they may have names given by the user, and commands and
  requests that mention them would silently break.
- Only A-Z are compared without case: full Unicode case folding needs a library.

## R6. Renderer interface

- **Decision**: `addMesh`, `removeMesh`, `addInstances`, `removeInstance` and `setPlacement`. Instances are
  kept in the order of their ids in the scene and in all renderers.
- **Rationale**: the same order means the same input for the top-level build after an undone delete as
  before it, and the same after switching the backend.
- **Top level: build, not refit**. A refit needs a structure built with the "allow update" flag and
  gets worse the further objects move, both of which would change the measured trace times. A build
  over a few objects costs almost the same.
- `setPlacement` reuses the buffers of the top level, whose sizes depend only on the number of instances.
- A placement does not touch the table with the geometry addresses.

## R7. Frames in flight

- **Decision**: every edit first waits for the outstanding frame of the renderer
  (`waitSubmitted` / `waitLaunched`), then changes and frees.
- **Rationale**: a renderer has at most one frame outstanding, so this costs at most one trace time
  and needs no deferred deletion. The shared frame buffers belong to the viewport and are not touched.

## R8. Undo

- **Decision**: a stack of up to 100 entries: "added mesh", "added instance", "removed mesh" (with all its
  instances), "removed instance", "instance before the change" and "name of the mesh before". No entry has
  geometry: a mesh lives only as long as it is in the scene. A removed mesh keeps its name, id, bounds, a
  fingerprint and its source.
- **Rationale**: the user wants the memory back after a delete (changed on 2026-12-23; before, the entry kept
  the mesh and undo was immediate).
- **Source**: `scene::MeshSource` is a variant that today only has `FileSource` (absolute path). Primitives
  (feature 012) become another alternative; whoever starts the loading decides how to make the mesh.
- **Undo of a mesh delete** loads the model like `/add mesh`: on the worker thread, with the queue standing
  still. File > Open and backend switches are not possible while a model loads, so the newest history entry is
  still the same when the mesh arrives. The mesh and all instances are then added in one step.
- **Has the file changed?** A 64-bit fingerprint of the loaded vertices and indices is compared. The time
  stamp of the file was rejected: copying a file back or saving it unchanged would give false warnings.
- **After a change of the file** the bounds, and with them `N` (R3), can differ. Position, rotation and scale
  are kept and the matrices of all its instances are composed again, also in the older history entries. With skew:
  `matrix * N_old^-1 * N_new`.
- **Failure**: the entry stays on the stack. The error names the full path.
- Models of the command line are added without an entry: they are where the user starts.

## R9. Matrix as a table

- **Decision**: a reply consists of text and table blocks; the panel draws tables with Dear ImGui.
- **Rationale**: the UI font is proportional, so columns made of spaces would not line up.

## R10. Meshes and instances on the GPU

- **Decision**: one bottom-level structure per mesh, one top-level entry per instance. The table that the
  shaders and the HIPRT kernel index by instance keeps one entry per instance; the entries of instances of the
  same mesh have the same addresses.
- **Rationale**: no shader and no kernel changes, so the trace times stay comparable with earlier features, and
  HIPRT, whose kernel only gets the number of the instance, works like Vulkan. The alternative, a table per
  mesh, saves 16 bytes per instance and needs an extra lookup in HIPRT.
- **Normals**: vertices come from the mesh, the inverse transpose from the instance that was hit. Both were
  already separate, so shared geometry needs no change.
- `addMesh` does not touch the top level: nothing refers to the mesh yet. `addInstances` takes a list, so that a
  mesh with many instances comes back, and a new backend is filled, with a single top-level build that
  succeeds or fails as a whole. `removeMesh` takes its instances out in the same step.

## R11. Decisions about the commands

- **`/add mesh` of a loaded model** is refused with a hint instead of adding an instance: the answer to one
  command should not depend on what was loaded earlier. File > Open has no way to ask for an instance, so there
  a loaded file gives another instance (FR-038).
- **Same file**: compared by `std::filesystem::equivalent`, because Windows ignores case in paths.
- **`/info` and `/bounds`** take both kinds. A mesh is described in its own coordinates, an instance in the
  scene; the option `mesh` of `/bounds` is therefore gone.
- **`/matrix`, `/position` and the other placement commands** need an instance, also when a mesh has only one:
  the same request would otherwise fail as soon as a second instance exists.
- **Same place**: only the position is compared, for instances of every mesh, because a new model inside
  another one is as easy to miss as a second copy.
- **Operations**: `AddMesh`, `AddInstance`, `DeleteMesh` and `DeleteInstance` are separate; `DescribeObject` and
  `RenameObject` take either kind. "Already loaded" is a result and not an error text, so that a language
  model gets the mesh to continue with.
