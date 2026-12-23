# Data Model: Scene Operations and Text Commands

Nothing is saved between runs.

| Type | Fields | Rules |
|------|--------|-------|
| `scene::Transform` | position, rotation (degrees), scale | FR-012, FR-013 |
| `scene::MeshSource` | variant: `FileSource` (absolute path) | where the mesh can be read again; primitives will be another alternative |
| `scene::SceneMesh` | id, name, geometry, source, fingerprint, bounds | the geometry is shared with nothing but loading and rendering; released when the mesh leaves the scene |
| `scene::SceneInstance` | id, mesh id, name, placement, transform, `transformExact` | its mesh is in the scene; placement is what is rendered; transform describes it, approximately when `transformExact` is false |
| `scene::Scene` | meshes, instances, next id | both in the order of their ids; one series of ids and one set of names for both |
| `scene::SceneEditor` | scene, mirror, undo history (100) | every change of the scene goes through it |
| `scene::ModelEntry` | name, path, sample | assets before samples with the same name |
| `operations::Operation` | one of the structs below | plain values, objects by reference text |
| `operations::Outcome` | one of the results below | or `core::Error` |
| `assistant::Reply` | blocks (text or table), error | shown under the command |

## Operations

| Operation | Arguments | Result |
|-----------|-----------|--------|
| `ListScene` | | `SceneList` (meshes, each with its instances) |
| `DescribeObject` | object (mesh or instance) | `MeshDescription` or `InstanceDescription` |
| `DescribeInstance` | instance | `InstanceDescription` |
| `ListModels` | | `ModelList` |
| `AddMesh` | model, name of the mesh (optional) | `MeshAdded` (mesh, first instance, instances at the same place) or `MeshAlreadyLoaded` |
| `AddInstance` | mesh, name of the instance (optional) | `InstanceAdded` (instance, instances at the same place) |
| `DeleteInstance` | instance | `InstanceDeleted` (with the mesh and its remaining instances) |
| `DeleteMesh` | mesh | `MeshDeleted` (with the number of deleted instances) |
| `RenameObject` | object (mesh or instance), name | `ObjectRenamed` (with the old name) |
| `ChangePosition` | instance, value, mode | `InstancePlaced` |
| `ChangeRotation` | instance, degrees, mode | `InstancePlaced` |
| `ChangeScale` | instance, factors, mode | `InstancePlaced` |
| `SetMatrix` | instance, matrix | `InstancePlaced` |
| `Undo` | | `ChangeUndone` (what was taken back, steps left, the source if its content has changed) |

`mode` is `Set` or `Change` (FR-014).

## References to meshes and instances

1. `#<number>`: the mesh or instance with this id.
2. A name, compared without the case of A-Z.
3. `<number>`: the mesh or instance with this id, if nothing has this name.

## Undo entries

| Change | Entry | Taken back by |
|--------|-------|---------------|
| add mesh | mesh id | removing the mesh and its instance |
| add instance | instance id | removing the instance |
| delete mesh | id, name, source, fingerprint and bounds of the mesh; all its instances | loading the mesh again, then adding it and its instances in one step |
| delete instance | the instance | adding it again; its mesh is still or again in the scene |
| rename mesh | mesh id, old name | restoring the name |
| rename instance, placement | the instance before | restoring name, placement and transform |

No entry keeps geometry in memory.
