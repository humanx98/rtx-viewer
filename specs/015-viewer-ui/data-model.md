# Data Model: Viewer UI with a Floating Panel

| Type | Content |
|------|---------|
| `operations::Undo::only` | the mark that must be the newest change; nothing: whatever is the newest |
| `SceneOperations::newestChange()` | number of the newest step; 0: nothing to take back |
| `SceneOperations::newestChange(group)` | the same when one undo takes back everything of the group, else 0 |
| `assistant::Changes` | number of changes, mark (0: cannot be taken back at once), taken back by its button |
| `assistant::Reply` | + `changes`, + `turn` (number of the message to Claude), + `detail` (a command or look of Claude) |
| `ui::PanelLayout` | panel, collapsed button and free area for a window, a scale and a state |
| `ui::MessageLog` | messages until cleared, and which of them are over the picture |

## Reply of Claude in the chat

```text
detail (turn n) shown as it comes -> answer (turn n) arrives -> details folded under its line -> unfolded by a click
                                  '-> late detail after Stop: shown where it is
```
