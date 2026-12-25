# Feature Specification: Viewer UI with a Floating Panel

**Feature Branch**: `015-viewer-ui` | **Created**: 2026-12-25 | **Status**: Draft

**Input**: The picture fills the window. One floating panel at the right has two modes, `Chat` and `Controls`. The owner agreed on
layout, order of the controls and the style "Graphite" from mockups shown in a chat.

**Terms**: *picture*: the rendered scene. *Panel*: the floating panel. *Free area*: the part of the picture that the open
panel does not cover. *Message*, *step of undo*: as in [feature 013](../013-viewer-control/spec.md).

## User Scenarios & Testing

### User Story 1 - Talk to Claude next to a large picture (Priority: P1)

The user writes or says what should happen, sees the scene change in the whole window, and takes a change back with one click.

**Why this priority**: the owner uses the chat for nearly everything.

**Independent Test**: start the viewer, send a message that changes the scene, press `Undo` under the answer.

**Acceptance Scenarios**:

1. **Given** a start, **Then** the panel is open on `Chat` and the picture fills the window.
2. **Given** a message that changed something, **When** it is answered, **Then** the chat shows the number of changes and `Undo`.
3. **Given** a change made after that message, **Then** its `Undo` can no longer be pressed.
4. **Given** Claude is working, **When** the user switches to `Controls` or collapses the panel, **Then** the work goes on, and the unsent
   text and the conversation are there when the user comes back.

### User Story 2 - Ordinary clicking (Priority: P1)

**Acceptance Scenarios**:

1. **Given** `Controls`, **When** a button, a switch or a list is used, **Then** the viewer does the same as with the text command, and `/undo`
   takes it back.
2. **Given** a setting changed through the chat, **Then** `Controls` shows the new value.
3. **Given** a setting that is not possible, **Then** it is dimmed and the reason appears on hover.

### User Story 3 - The panel lies over the picture (Priority: P2)

**Acceptance Scenarios**:

1. **When** the panel is opened or collapsed, **Then** the picture beside it does not change at all.
2. **When** the scene or an object is framed or the camera is reset, **Then** it is in the middle of the window, with the panel open or collapsed.
3. **Given** the pointer over the panel, **When** the user drags, scrolls or types, **Then** the camera does not move.

### User Story 4 - Readable on every display (Priority: P1)

**Acceptance Scenarios**:

1. **Given** scaling of 100, 150 or 200 %, Ukrainian or English, long names or a small window, **Then** text is vertically centred in
   its control, and nothing is clipped or overlaps. A name that does not fit ends with `…` and is complete on hover.

### Edge Cases

- A window that is smaller than the panel, or so narrow that nearly nothing is free beside it.
- A recording while the panel is collapsed or switched with the keyboard.
- Changes of the user between the changes of one message.
- An error while `Controls` is shown or the panel is collapsed.
- `Undo` pressed while another change waits.
- Display scaling that changes while the viewer runs.

## Requirements

### Layout

- **FR-001**: The picture MUST fill the window. FPS and trace time are at the top left, the panel at the right with a margin.
- **FR-002**: The panel MUST be 256 px wide at 100 %, collapse with a minus button to one button `Panel`, and open on `Chat`.
- **FR-003**: Switching and collapsing MUST NOT lose the conversation, unsent text, or work in progress. A recording ends when its button
  is no longer shown; its text goes to the input field and is not sent.
- **FR-004**: There is no menu bar. `Ctrl+O` and `Ctrl+Q` MUST work, also while text is being typed.
- **FR-005**: Input over the panel MUST NOT move the camera.
- **FR-006**: The panel MUST NOT influence the camera or the picture (changed after the user tried the first version, which moved the picture beside the panel). Snapshots MUST show the scene as before, without the panel and centred.
- **FR-007**: What takes time on the GPU or in the background MUST be visible also when `Chat` is not.

### Chat

- **FR-008**: Messages of the user are grey bubbles at the right, answers are plain text at the left. Every message can be copied.
- **FR-009**: Under a message that changed something there MUST be the number of changes and `Undo`. `Undo` MUST take back exactly these changes or
  nothing; when that is not possible, it is not offered.
- **FR-010**: The changes made by Claude MUST be visible as text commands: while it works, and afterwards on request.
- **FR-011**: While an answer is awaited, there MUST be the state, the seconds and `Stop`.
- **FR-012**: The input box has the text, who answers, the button for speech (held while speaking) and `Send`. Recording level,
  recognition, downloads with `Cancel`, missing or signed-out Claude Code and errors MUST have a place.
- **FR-013**: Before the first message the chat MUST say what leaves the computer.

### Controls

- **FR-014**: Order: Scene (`Open OBJ`, `Undo`, `Clear`); Camera (`Front`, `Side`, `Top`, `Reset`); Rendering (Picture, Renderer, GPU, Viewport GPU, Frames in
  flight, VSync, Shared buffer, Shared semaphore, Messages); `Voice and Claude`, which can be expanded.
- **FR-015**: Every setting that existed before MUST still be there, with the reason when it is not available.
- **FR-016**: Every control MUST use the operations of the viewer, so that there is one history for undo.
- **FR-017**: On/off settings are switches with a knob: orange when on, grey when off.
- **FR-018**: An error MUST also appear in red over the picture.

### Appearance

- **FR-019**: Colours, radii and distances follow "Graphite" ([contract](contracts/ui.md)). Orange only for the selected mode, `Send` and switches that
  are on; red only for errors and the running recording.
- **FR-020**: The interface MUST follow the scaling of the display, also when it changes.
- **FR-021**: Appearance MUST be separate from logic, so that the UI library can be replaced.

## Success Criteria

- **SC-001**: In screenshots of every state at 100, 150 and 200 % no text is shifted, clipped or overlapped.
- **SC-002**: Every setting of the former panels can be reached in `Controls` with at most two clicks and scrolling.
- **SC-003**: With a picture of the same size, the frame rate is not lower than before by more than 5 %.
- **SC-004**: No validation message on any backend.

## Assumptions and Scope

- `Side` looks from the right (+X), like `/camera right`.
- Not wanted by the owner: an object list, a section `Advanced`, a blurred background, another UI library.
- The panel cannot be moved or resized. The mode and the settings are not remembered between runs, as before.
- Linux is implemented but cannot be tested on this machine.
