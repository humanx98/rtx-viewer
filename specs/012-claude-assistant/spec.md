# Feature Specification: Claude Controls the Scene

**Feature Branch**: `012-claude-assistant` | **Created**: 2026-12-23 | **Status**: Draft

**Input**: The viewer offers its scene operations over MCP. Its own Assistant chat can use Claude, by running the
user's installed Claude Code, as an alternative to the local model. The same server can be used from an ordinary
Claude Code session. It must not cost anything beyond the user's Claude subscription.

**Terms**: *mesh*, *instance* and *object* as in [feature 010](../010-scene-commands/spec.md). *Local model*: the
language model of [feature 011](../011-language-model/spec.md). *Snapshot*: the viewport as an image. *External
session*: a Claude Code session that the user started, not the viewer.

## User Scenarios & Testing

### User Story 1 - Ask Claude in the chat of the viewer (Priority: P1)

The user chooses Claude in the Assistant panel and writes or dictates "Постав чайник на куб". Claude reads the
sizes, moves the teapot and answers in Ukrainian. "Підніми її ще трохи" afterwards works too.

**Why this priority**: it is what the local model cannot do and the reason for the feature.

**Independent Test**: with Claude Code signed in, send the ten requests of [quickstart.md](quickstart.md).

**Acceptance Scenarios**:

1. **Given** Claude is chosen, **When** the user asks for something with several steps, **Then** the scene changes,
   the chat shows each change as a text command, and Claude's answer appears while it is written.
2. **Given** an earlier message about an object, **When** the user writes "підніми її ще трохи", **Then** the same
   object moves.
3. **Given** a question about the matrix or the size of an object, **When** it is sent, **Then** the answer has the
   real values and nothing changes.
4. **Given** a message that did several things, **When** the user sends `/undo` once, **Then** all of them are
   taken back.
5. **Given** an impossible request, **When** it is sent, **Then** nothing changes and Claude says why.
6. **Given** any choice, **When** a message starts with `/`, **Then** it works at once and without a model.

---

### User Story 2 - Claude can do nothing else (Priority: P1)

**Why this priority**: the process runs with the rights of the user, on a machine with their files.

**Independent Test**: ask Claude in the chat to read a file, run a command and open a web page; look at the list of
tools that the process reports; send requests to the port without the key and with an `Origin`.

**Acceptance Scenarios**:

1. **Given** Claude is chosen, **When** the user asks for the content of a file, **Then** it is not read.
2. **Given** hooks, MCP servers, plugins or instructions in the user's or a project's settings of Claude Code,
   **When** the viewer starts Claude, **Then** none of them is used.
3. **Given** the running server, **When** a web page or a program without the key sends a request, **Then** it is
   refused.
4. **Given** a working or waiting Claude process, **When** the viewer is closed, crashes or is killed, **Then** the
   process ends too.

---

### User Story 3 - No surprise about costs and data (Priority: P1)

**Acceptance Scenarios**:

1. **Given** Claude is chosen, **When** the user looks at the panel, **Then** it says that messages, scene data and
   snapshots leave the computer, which login is used and which model answers.
2. **Given** `ANTHROPIC_API_KEY` in the environment, **When** Claude is used, **Then** the key is not.
3. **Given** a Claude Code that is signed in with an API key, **When** a message is sent, **Then** it is refused with
   an explanation.
4. **Given** no Claude Code, no sign-in, no network or a used-up limit, **When** a message is sent, **Then** the chat
   says which of these it is and what to do.

---

### User Story 4 - Control the viewer from an ordinary Claude Code session (Priority: P2)

**Acceptance Scenarios**:

1. **Given** the switch for other sessions is on and the command from the panel was run once, **When** the user asks
   an ordinary session to change the scene, **Then** it does, and the chat of the viewer shows the change.
2. **Given** the switch is off, **When** a session tries, **Then** there is no server.

### Edge Cases

- `Stop` while Claude thinks, and while an operation runs; a message while another one is worked on.
- A `/` command or an external session changes the scene while Claude works.
- A snapshot while rendering is paused, while the window is minimised, without a renderer, in an empty scene.
- The backend is being switched or a model is loading when a tool is called.
- Claude Code is updated and has a new built-in tool; its messages have unknown fields.
- The process crashes or hangs; the saved conversation is gone.
- The port for external sessions is taken, for example by a second viewer.
- A scene with thousands of instances; names in Ukrainian and with spaces.

## Requirements

### Choice

- **FR-001**: The panel MUST offer the local model and Claude. The local model is the default at every start.
- **FR-002**: With Claude chosen, the panel MUST always show that messages, scene data and snapshots are sent to
  Anthropic; with the local model, that nothing leaves the computer.
- **FR-003**: The panel MUST offer several Claude models, with a quick one as the default, and show the one that
  really answers.
- **FR-004**: Choosing Claude MUST free the video memory of the local model.

### Conversation

- **FR-005**: Claude MUST remember the earlier messages to it in this run of the viewer, also after `Stop`, after an
  idle time and after a change of the model. The user MUST be able to begin a new conversation.
- **FR-006**: The answer MUST appear while it is written. The panel MUST show the state with the elapsed time and
  offer to stop.
- **FR-007**: Every change MUST be shown as the text command that does the same, with its result.
- **FR-008**: One `/undo` MUST take back what one message changed. When other changes were made in between, `/undo`
  takes back the parts before and after them separately.
- **FR-009**: After `Stop`, earlier changes stay, no further one is made, and the answer says how to take them back.

### Tools

- **FR-010**: Each operation of feature 010 MUST be reachable with structured parameters and a structured result.
  Errors MUST say what is possible, so that Claude can correct itself.
- **FR-011**: A snapshot MUST show the present scene from the user's viewpoint, also while rendering is paused,
  without resuming it and without changing the measured times.
- **FR-012**: Tools MUST work while the window is minimised.
- **FR-013**: There MUST be no tool for files, settings, the camera or the system. Models are loaded by the names of
  the model list only.

### Server

- **FR-014**: The server MUST be off by default, listen on 127.0.0.1 only and require a key. The key for the process
  of the viewer MUST be new at every start and MUST NOT be on a command line.
- **FR-015**: Requests with an `Origin` header or a foreign `Host` MUST be refused, also with the right key.
- **FR-016**: External sessions MUST have a switch, a port and a key of their own. The panel MUST give the command
  that registers the server. No key may end up in git.

### Process

- **FR-017**: Claude MUST have the tools of the viewer only. When the process reports any other tool, it MUST be
  ended before it gets the message.
- **FR-018**: Settings, hooks, plugins, skills, memory and MCP servers of the user or of a folder MUST NOT be loaded.
- **FR-019**: The process MUST start with the first message, without a window, and end after a time without use,
  with `Stop`, when the local model is chosen, and with the viewer in every case.
- **FR-020**: Only a sign-in with a Claude subscription MUST be used. When Claude Code reports paid usage beyond the
  limit, the message MUST be ended and the user told.
- **FR-021**: The user interface MUST NOT wait for Claude, the process or the network.

## Success Criteria

- **SC-001**: At least 9 of the 10 requests of the quickstart do what was meant.
- **SC-002**: Half of the simple requests are finished within 6 s with the default model.
- **SC-003**: No test makes Claude read a file, run a command or open a web page.
- **SC-004**: No Claude process is left 5 s after the viewer ended, in each of the three ways.

## Assumptions and Scope

- Claude Code 2.1.259 or newer is installed with its native installer and signed in by the user.
- Money can still be charged when the user has switched on paid usage beyond the limit in their account: the viewer
  learns this only from the first answer that uses it. The README says so.
- Out of scope: moving the camera, new shapes, colours, saving the chat, other cloud models, other computers.
- Linux is implemented but cannot be tested on this machine.
