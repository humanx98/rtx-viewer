# Feature Specification: Many Operations in One Call

**Feature Branch**: `014-operation-lists` | **Created**: 2026-12-25 | **Status**: Draft

**Input**: Claude gives the viewer an ordered list of operations and questions in one tool call; the viewer carries it out
between two frames, all or nothing. Claude is selected in the Assistant panel at the start.

**Terms**: *list*: the operations of one call. *Entry*: one of them, counted from 1. *Question*: an entry that only
reads. *Change*: every other entry. *Message*, *step of undo*: as in [feature 013](../013-viewer-control/spec.md).

## User Scenarios & Testing

### User Story 1 - Many objects at once (Priority: P1)

The user asks Claude for 100 pairs "Lucy standing on a cube" in a grid of 10 by 10. The pairs appear together, and one `/undo` takes
them back.

**Why this priority**: until now every addition and every placement was a call of its own, about 400 for this request.

**Independent Test**: send the request, count the calls, look at a snapshot, send `/undo`.

**Acceptance Scenarios**:

1. **Given** a list of additions and placements, **When** it is called, **Then** no frame shows a part of it.
2. **Given** a list with a model that is not loaded, **When** it is called, **Then** the model is loaded first and the rest is as in 1.
3. **Given** a message with several lists and single calls, **When** `/undo` is sent once, **Then** scene, camera and settings
   are as before the message.

### User Story 2 - A mistake changes nothing (Priority: P1)

**Acceptance Scenarios**:

1. **Given** a list whose first, middle or last entry fails, **When** it is called, **Then** scene, camera, settings and history of
   undo are as before, and the answer has the number of the entry and the reason.
2. **Given** changes made earlier by the same message, **When** a list fails, **Then** those stay.

### User Story 3 - Many questions at once (Priority: P2)

**Acceptance Scenarios**:

1. **Given** a list that moves an object, describes it and moves it again, **When** it is called, **Then** the description has the
   place after the first move.
2. **Given** a list of questions only, **When** it is called, **Then** there is no new step of undo.

### User Story 4 - Other sessions (Priority: P2)

**Acceptance Scenarios**:

1. **Given** a session that may only read, **When** it sends a list of questions, **Then** it is answered; **When** the list has
   one change, **Then** all of it is refused.

### User Story 5 - Claude answers from the start (Priority: P2)

**Acceptance Scenarios**:

1. **Given** a new start, **Then** `Claude` is selected, and nothing is sent and no process runs before the first message.
2. **Given** a computer without Claude Code or without a login, **When** a message is sent, **Then** the chat explains it, `Claude`
   stays selected, and the user can choose the local model.

### Edge Cases

- An empty list, one over the limit, an unknown tool in the middle, too many or too few values.
- A list that deletes a mesh and loads it again, or fails after deleting it.
- The renderer has no memory left at the end of a list.
- Answers that are longer than a client takes.
- A list with one name for an object that the list itself adds or renames.

## Requirements

### Lists

- **FR-001**: One call MUST carry an ordered list of changes and questions, at most 1000. All tools of the server can be used, except
  those of FR-008.
- **FR-002**: The entries MUST run in their order between two frames. A question MUST see what the entries before it did.
- **FR-003**: When an entry fails, or the renderer cannot show the result, nothing of the list may remain: scene, camera, settings and
  history as before. The answer MUST have the number of the entry and the reason.
- **FR-004**: The changes of a list MUST belong to the undo step of their message. A list without changes adds no step.
- **FR-005**: The answer MUST have the full answer of every question with the number of its entry, and for the changes only
  a summary. Names that the viewer chose MUST be in it.
- **FR-006**: When the answers together are longer than a client takes, the answer MUST name the entries that were left out.
- **FR-007**: A model that is needed and not loaded MUST be read before the list runs. When it cannot be read, the entry has failed.
- **FR-008**: Refused in a list, before anything runs: undo, both snapshots, another list, and the settings `backend`, `gpu` and
  `viewport-gpu`. The answer says to use the single tool.
- **FR-009**: However long the list, the top-level structure MUST be built once for it, and once when it is undone, unless
  models have to be read again.
- **FR-010**: The chat MUST show a list as a number of changes with the first commands, and `/undo` MUST NOT name every change of
  a long one.
- **FR-011**: The single tools, the text commands and the local model MUST work as before.

### Other sessions

- **FR-012**: The user MUST be able to let other sessions read without letting them change anything. Without the permission `May change
  this scene`, single tools and lists that change something MUST be refused, also saving a snapshot.
- **FR-013**: Both MUST be off at the start. Claude in the panel is not concerned by them.

### Claude at the start

- **FR-014**: `Claude` MUST be selected at the start; `RTX_VIEWER_ASSISTANT=local` selects the local model. The choice is not
  remembered between runs, as before.
- **FR-015**: The viewer MUST NOT start Claude Code, check the login, open a port or send anything before the first message.
- **FR-016**: The viewer MUST NOT change the selection by itself.

## Success Criteria

- **SC-001**: 100 pairs through the chat need at most 10 calls.
- **SC-002**: The list for them takes the viewer less than 0.2 s when the models are loaded.
- **SC-003**: One `/undo` brings back the picture from before the message.
- **SC-004**: No validation message on any backend.

## Assumptions and Scope

- An answer cannot be used by a later entry of the same list; Claude asks first and changes then.
- Not wanted by the owner: a command for grids or repetition; position, rotation and scale in the command that adds.
- Lists are for MCP clients. The local model keeps its own format.
- Linux is implemented but cannot be tested on this machine.
