# Implementation Plan: Claude Controls the Scene

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Date**: 2026-12-23

## Summary

A small MCP server in the viewer offers the operations of feature 010 and a snapshot. For a message to Claude the
viewer runs `claude -p`, which connects to this server, and shows what it does and says. No new library: the server
uses the sockets, HTTP and JSON of `rtx_core`, the process uses `ChildProcess`.

## Structure

```text
prompts/scene_tools.txt     what the scene is and how to use the tools (for every client)
prompts/claude.txt          how to answer in the chat (only for the process of the viewer)
src/core/child_process*     + environment, working directory, input text, reading the output
src/core/local_socket*      + listening on 127.0.0.1
src/core/local_http.*       + the server side
src/core/json.*             + writing values
src/core/png.*, base64.hpp, random_key.hpp, output_file.hpp
src/mcp/protocol.*          JSON-RPC and MCP as text; access checks
src/mcp/server.*            threads and connections; calls wait for the UI thread
src/mcp/scene_tools.*       tools -> operations; results -> JSON; snapshots
src/claude/protocol.*       arguments, environment, lines of the output (text only)
src/claude/claude_code.*    the process
src/assistant/claude_chat.* state of one message; connects process, server, operations and chat
src/operations/, src/scene/ + undo groups that are named by the caller
```

```text
message -> ClaudeChat -> ClaudeCode (worker thread) -> claude (process) -> Anthropic
              ^                                          |
              |  text of the answer                      | MCP, HTTP on 127.0.0.1
              '-- SceneTools (UI thread) <- McpServer <--'
                        '-> SceneOperations::submitBatch, snapshot -> result
```

## Constitution Check

| Principle | Result |
|-----------|--------|
| I (toolchain, errors) | PASS. Failures are `std::expected` errors or events and are shown in the chat. |
| II (isolation) | PASS. A snapshot uses `Renderer::render` only. |
| III (decoupling) | PASS. The CPU frame contract is used as it is; the frame stays RGBA32F until it is encoded. |
| IV (performance) | PASS. Snapshot frames are not part of the statistics. |
| V (scene model) | PASS. The scene changes only through the operations. |
| VII (dependencies) | PASS with amendment 2.5.0. No new library; Claude Code is an optional tool of the user. |
| VIII (unit tests) | PASS. Protocols, tools, chat and server are tested without Claude; the server on a local socket. |
| IX (assistant) | PASS with amendment 2.5.0: the local model stays the default. |
| X (Claude, MCP) | PASS. New with amendment 2.5.0. |
| Platforms | PASS. Only `child_process` and `local_socket` have files for each platform. Linux is not tested here. |

No deviations.
