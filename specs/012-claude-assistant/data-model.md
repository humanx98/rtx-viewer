# Data Model: Claude Controls the Scene

| Type | Content |
|------|---------|
| `mcp::ToolInfo` | name, title, description, JSON schema of the parameters, whether it only reads |
| `mcp::ToolResult` | text (JSON), optional PNG, whether it is an error |
| `mcp::Server` | port, key; gives `mcp::Call` objects to the UI thread, which answers each once |
| `mcp::SceneTools` | runs calls on `SceneOperations`; reports each finished step to who asked for it |
| `claude::Question` | text, model, conversation id, whether it is the first message, port and key of the server |
| `claude::Agent::Event` | `LoginChecked`, `Started`, `Text`, `Retrying`, `Answered`, `Failed` |
| `scene::UndoGroup` | names the changes that are taken back together |

## States of a message to Claude (`ClaudeChat::State`)

```text
Idle -> Waiting -> Starting -> Thinking <-> Working -> Idle
             \________\__________\___ Stop or failure __/
```

- *Waiting*: earlier operations are not finished. *Working*: a tool of the viewer runs.
- `Stop` ends the process at once. An operation that has begun is finished; nothing follows it.
