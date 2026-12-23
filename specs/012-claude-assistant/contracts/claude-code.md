# Contract: Process of Claude Code

**Program**: `RTX_VIEWER_CLAUDE`, else `claude` in `PATH`, else `~/.local/bin/claude`. On Windows only `claude.exe`.

**Before the first message**: `claude auth status` (JSON). Needed: `loggedIn: true`, `authMethod: "claude.ai"`,
`apiProvider: "firstParty"`. Shown: `subscriptionType`. The address of the account is not read.

**Message**: `claude -p --output-format stream-json --verbose --include-partial-messages --model <m> --effort low
--max-turns 40 --session-id|--resume <uuid> --system-prompt <text>` and the arguments of research R3; the message is the
standard input. Working directory `.cache/claude`.

**Environment**: that of the viewer without `ANTHROPIC*`, `CLAUDE*` (except `CLAUDE_CONFIG_DIR`) and
`AWS_BEARER_TOKEN_BEDROCK`; added: the variables of research R3, `RTX_VIEWER_MCP_KEY`,
`CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC=1`, `CLAUDE_CODE_MAX_RETRIES=3`, `ENABLE_TOOL_SEARCH=false`.

**Output**, one JSON object in each line; unknown ones are ignored:

| Line | Use |
|------|-----|
| `system`/`init` | `model` is shown. A tool without `mcp__viewer__`, or `apiKeySource` other than `none`: the process is ended. |
| `stream_event` with `text_delta` | text of the answer; a new block replaces the text before it |
| `system`/`api_retry` | "trying again" |
| `rate_limit_event` | `isUsingOverage: true`: the process is ended. `resetsAt` is shown when the limit is reached. |
| `assistant` with `error` | kind of the failure |
| `result` | end; `result` is the answer, `is_error` a failure |

No line for 120 s, or an end without `result`: failure. "No conversation found" after `--resume`: a new conversation is
begun with the same message, and the chat says so.
