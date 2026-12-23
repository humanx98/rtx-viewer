# Data Model: Scene Operations and Text Commands

Nothing is saved between runs.

| Type | Fields | Rules |
|------|--------|-------|
| `scene::Transform` | position, rotation (degrees), scale | FR-012, FR-013 |
| `scene::MeshSource` | variant: `FileSource` (absolute path) | where the mesh can be read again; primitives will be another alternative |
| `scene::SceneObject` | id, name, mesh, source, fingerprint, bounds, placement, transform, `transformExact` | placement is what is rendered; transform describes it, approximately when `transformExact` is false |
| `scene::SceneEditor` | scene, mirror, undo history (100) | every change of the scene goes through it |
| `scene::ModelEntry` | name, path, sample | assets before samples with the same name |
| `operations::Operation` | one of the structs below | plain values, objects by reference text |
| `operations::Outcome` | one of the results below | or `core::Error` |
| `assistant::Reply` | blocks (text or table), error | shown under the command |

## Operations

| Operation | Arguments | Result |
|-----------|-----------|--------|
| `ListObjects` | | `ObjectList` |
| `DescribeObject` | object | `ObjectDescription` |
| `ListModels` | | `ModelList` |
| `AddModel` | model, name (optional) | `ObjectAdded` |
| `DuplicateObject` | object, name (optional) | `ObjectAdded` (with the original) |
| `DeleteObject` | object | `ObjectDeleted` |
| `RenameObject` | object, name | `ObjectRenamed` (with the old name) |
| `ChangePosition` | object, value, mode | `ObjectPlaced` |
| `ChangeRotation` | object, degrees, mode | `ObjectPlaced` |
| `ChangeScale` | object, factors, mode | `ObjectPlaced` |
| `SetMatrix` | object, matrix | `ObjectPlaced` |
| `Undo` | | `ChangeUndone` (what was taken back, steps left, the source if its content has changed) |

`mode` is `Set` or `Change` (FR-014).

## References to objects

1. `#<number>`: the object with this id.
2. A name, compared without the case of A-Z.
3. `<number>`: the object with this id, if no object has this name.

## Undo entries

| Change | Entry | Taken back by |
|--------|-------|---------------|
| add, duplicate | id | removing the object |
| delete | id, name, placement, transform; source, fingerprint and bounds of the mesh | sharing the mesh of another object or loading it again, then adding the object with its id |
| rename, placement | id, name, placement, transform before | restoring name, placement and transform |

No entry keeps a mesh in memory.
