# Contract: MCP Server and Tools

`POST http://127.0.0.1:<port>/mcp`, JSON-RPC 2.0, `Authorization: Bearer <key>`.

| Request | Answer |
|---------|--------|
| wrong path | 404 |
| `Origin` present, or another `Host` | 403 |
| missing or wrong key | 401 |
| GET, DELETE and others | 405 |
| body that is not JSON / over 1 MB / head over 16 KB | 400 / 413 / 431 |
| notification or response | 202 |
| `initialize`, `ping`, `tools/list`, `tools/call` | 200 with the result |
| another method, an unknown tool | 200 with error -32601, -32602 |

The key is checked last, so a web page never learns whether a key is right. A failed operation is a result with
`isError: true` and the message that the user would get. A call that is not answered within 50 s gets an error; when it had
not begun, it is not carried out.

| Tool | Parameters | Operation |
|------|------------|-----------|
| `list_scene` | `skip` (optional) | `ListScene`; at most 100 instances in one answer |
| `describe_object` | `object` | `DescribeObject` |
| `list_models` | - | `ListModels` |
| `add_object` | `model`, `name` (optional) | `AddObject` (becomes `AddMesh` or `AddInstance`) |
| `delete_instance` | `instance` | `DeleteInstance` |
| `delete_mesh` | `mesh` | `DeleteMesh` |
| `rename_object` | `object`, `name` | `RenameObject` |
| `set_position`, `move` | `instance`, `x`, `y`, `z` | `ChangePosition` |
| `set_rotation`, `rotate` | the same, in degrees | `ChangeRotation` |
| `set_scale`, `scale_by` | the same, factors | `ChangeScale` |
| `set_matrix` | `instance`, `rows` (12 numbers, row by row) | `SetMatrix` |
| `undo` | - | `Undo` |
| `take_snapshot` | - | picture as PNG, camera, axes |

Vectors are `[x, y, z]`, a box is `{"min", "max", "size"}` in the scene, a matrix has its rows. An `instance` can also be the
name of a mesh with one instance. Paths of files are not part of any result.
