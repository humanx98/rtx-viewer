# Contract: Panel, Files and Environment

| Element | Behaviour |
|---------|-----------|
| `Local model` / `Claude` | who answers sentences; cannot be changed while one is worked on |
| Line below | where the data goes; with Claude also the plan and the model that answered last |
| History | the changes as text commands with results, what was looked at, then the answer |
| Status line | waiting, starting, thinking, working with seconds and `Stop`; the answer while it is written |
| `Claude settings` | model, `New conversation`, `Check the login again` |
| `Other Claude Code sessions` | switch, address, `Copy the command` |

| Path (ignored by git) | Content |
|------|---------|
| `.cache/claude/` | empty working directory |
| `.cache/mcp_key` | key for external sessions; delete it to get a new one |

| Variable | Effect |
|----------|--------|
| `RTX_VIEWER_ASSISTANT=claude` | Claude is chosen at the start |
| `RTX_VIEWER_CLAUDE_MODEL` | `haiku`, `sonnet`, `opus` or a full name |
| `RTX_VIEWER_CLAUDE` | path of the program |
| `RTX_VIEWER_MCP=1` | the server for other sessions is on at the start |
| `RTX_VIEWER_MCP_PORT` | its port |

`RTX_VIEWER_COMMANDS`: `@<seconds> <command>` is sent that long after the one before it, also while a message is worked on;
`@<seconds> stop` presses `Stop` for Claude.
