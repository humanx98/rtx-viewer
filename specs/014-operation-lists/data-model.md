# Data Model: Many Operations in One Call

| Type | Content |
|------|---------|
| `operations::ListResult` | the steps that were run; on a failure the index of the entry (if it is about one) and the error |
| `operations::kLongestList` | 1000 |
| `SceneOperations::Observer` | called after every entry while the scene is as this entry left it. After a model was read it starts again with entry 0 |
| `SceneEditor` collection | copy of the scene, length of the history at the beginning, steps that were taken back since |
| `scene::UndoneChange::whole` | number that changes with one description have in common; 0: none |
| `mcp::Access` | `Read` or `Change` |
| `mcp::Finished` | steps of a call and whether it was a list |

## States of a list

```text
queued -> running -> committed -> answered
             |  '-> a model is missing: taken back, file is read -> running (from entry 1)
             '-> an entry fails, or commit fails: taken back -> answered with the error
```
