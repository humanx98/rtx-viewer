# Research: Claude Controls the Scene

Checked on 2026-12-23 with Claude Code 2.1.296 on Windows 11.

## R1 Costs and permission

- `claude -p` with a subscription login uses the normal limits of the subscription
  (support.claude.com, article 15036540, October 30, 2026). No change is announced.
- `ANTHROPIC_API_KEY` always wins over the subscription with `-p`. `--bare` cannot use the subscription.
- The legal page (code.claude.com/docs/en/legal-and-compliance) forbids products that offer the claude.ai login or
  route requests through plan credentials for their users. It allows a user to sign in to the unmodified program.
  It does not mention a program that starts the Claude Code of its own user. The viewer therefore never touches
  the login and is meant for the person who runs it, not as a service for others.

**Decision**: the process gets the environment of the viewer without every variable that starts with `ANTHROPIC` or
`CLAUDE` and without the Bedrock key; only `CLAUDE_CONFIG_DIR` (where the user's login is) stays. Settings files, which can
also hold a key, are not loaded (R3). Before the first message `claude auth status` must report `claude.ai` as the
method; the panel shows the plan. During an answer, `apiKeySource` other than `none` and `isUsingOverage: true` end the process.
Alternative: a list of the known dangerous variables. Rejected: new ones appear, and none of the others is needed.

## R2 One process for each message

Two messages, a small scene, answers without text before the tool call; one run each:

| | First message | Second, "raise it a little more" |
|-|-|-|
| Haiku, process stays open | 3.8 s (looked at the scene first) | 2.2 s |
| Haiku, one process for each message | 2.8 s | 2.4 s |
| Sonnet, effort low, process stays open | 2.7 s | 2.0 s |

A process needs 0.4 to 0.5 s until it asks Claude, and ends 0.03 s after its answer.

**Decision**: one process for each message; `--session-id` for the first, `--resume` for the others. Nothing is left in
memory between messages, `Stop` ends the process, a crash costs one message, and another model is only another argument.
The price is about 0.4 s. Claude Code keeps the conversation, with its pictures, in its own folder in the user's
profile and deletes it after 30 days.

## R3 Only the tools of the viewer

| Argument | Effect |
|----------|--------|
| `--tools ""` | no built-in tool |
| `--strict-mcp-config --mcp-config <json>` | only the server of the viewer |
| `--restricted --setting-sources ""` | no settings, hooks or plugins of the user or the folder |
| `--disable-slash-commands`, `--no-chrome` | no skills, no browser |
| `--permission-mode dontAsk --allowedTools "mcp__viewer__*"` | what is not allowed is refused, never asked |
| `CLAUDE_CODE_DISABLE_CLAUDE_MDS`, `CLAUDE_CODE_DISABLE_AUTO_MEMORY` | no instructions and memories from files |

The first message of the process lists its tools: exactly those of the viewer. The viewer checks this list each time, because
a new version of Claude Code could add something. The working directory is an own empty folder, `.cache/claude`, so
that the saved conversations are apart from those of the user.

## R4 Access to the server

Two servers with the same tools, both off until needed:

| | For the process of the viewer | For external sessions |
|-|-|-|
| On | from the first message to Claude, while Claude is chosen | while the switch in the panel is on |
| Port | any free one | 47391, or `RTX_VIEWER_MCP_PORT` |
| Key | new at every start of the viewer, in an environment variable of the process | made once, in `.cache/mcp_key` (ignored by git) |

- Two servers keep the keys apart, and what the process does can be told from what a session does.
- An external session needs an address and a key that stay the same. `claude mcp add --header` keeps the key in the
  user's profile. A `.mcp.json` in the repository would load the server into every session here and invites to
  commit the key. `headersHelper` could read a new key at every start, but its command needs other quotes in each shell.
- The process gets `${RTX_VIEWER_MCP_KEY}` in the configuration; Claude Code replaces it. Command lines are visible to
  other programs, environments only to those of the same user.
- Any `Origin` is refused: Claude Code sends none, a browser always does for POST. `Host` must be `127.0.0.1` or
  `localhost` with the port, against DNS rebinding. On Windows the port is taken exclusively.

## R5 Protocol

Streamable HTTP without sessions and without streams: each POST gets one JSON answer; GET and DELETE get 405. Versions
2025-11-25, 2025-06-18 and 2025-03-26 with the `initialize` handshake. Claude Code asks for `server/discover` of the
revision 2026-07-28 first and goes back to the handshake when the method is unknown. That revision would add checks but
no function that is needed here.

Tools are never deferred for the process (`ENABLE_TOOL_SEARCH=false`): searching for them costs a turn.

## R6 Undo

The changes of one message get one group in the undo history, whenever they arrive. Changes that others make in between
split the group into parts that are taken back one after the other; anything else would undo in the wrong order.
Holding back `/` commands while Claude works was rejected: they have to work at once.
Calls of an external session are one step each: the viewer does not see where a message begins.

## R7 Snapshots

- **How**: one extra frame through the CPU path of the active renderer, with the camera of the user. It needs neither the
  viewport nor the GPU frame path, works on every backend, while paused and minimised, and is not counted in the statistics.
- **Size**: the shape of the viewport, longest side 768 pixels: about 440 tokens in 16:9, enough to see
  where things are.
- **Format**: PNG, 8 bits per channel. A small encoder in `src/core` (fixed Huffman codes) is about 150 lines; a library
  would be a new dependency. JPEG blurs the edges that matter here.
- The answer also names where the camera is and which scene axis points right in the picture.

## R8 Scene data in the message

The process gets the present scene (names, positions, rotations, scales, boxes) in front of each message when it changed
and is not longer than 6000 characters. This saves the call of `list_scene`, about 1 s.

## R9 Which model

Low effort. The ten requests of [quickstart.md](quickstart.md) with Haiku: nine right, median 3.8 s; one was wrong because of
the instructions (place and rotate in the order of the message), which were corrected. The three hardest
afterwards, once with each model:

| | Two steps, touching boxes | Same height | On top | Result |
|-|-|-|-|-|
| Haiku | 6.3 s | 5.0 s | 4.1 s | all right |
| Sonnet | 6.7 s | 5.0 s | 4.4 s | all right; wrote Markdown in spite of the instructions |

**Decision**: Haiku is the default: as good here, not slower, and it uses the least of the plan. Sonnet and Opus can be
chosen by their short names, which always mean the newest one. The model that really answered is shown as Claude
Code reports it. This is a small sample; Opus was not tried.

## R10 Errors

`error` in the answer of the process: `authentication_failed`, `rate_limit`, `billing_error`, `overloaded`, `model_not_found` and
others. Without a network there are `api_retry` lines and then `server_error`. `CLAUDE_CODE_MAX_RETRIES=3` limits the waiting. An
expired login is reported only here: `claude auth status` still says that the user is signed in.
