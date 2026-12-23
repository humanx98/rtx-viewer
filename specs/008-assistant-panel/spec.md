# Feature Specification: Assistant Panel with Voice Input

**Feature Branch**: `008-assistant-panel`

**Created**: 2026-12-23

**Status**: Implemented; live microphone and Linux checks open

**Input**: User description: "Add an Assistant panel with a text chat and push-to-talk voice input that is transcribed on this machine. There are no AI replies yet: the goal is to see how well speech is recognised, Ukrainian with many English technical terms, before a language model is connected."

## Clarifications

### Session 2026-12-23

Decided by the owner:

- Q: How is recording controlled? → A: Push-to-talk. It runs only while the microphone button is
  held; no Stop click and no keyboard shortcut.
- Q: What happens to the recognised text? → A: It is added to the text in the input field. The user
  may edit it and sends it with `Send` or `Enter`. It is never sent automatically.
- Q: Where does recognition run? → A: Locally, on the GPU by default, with the CPU as fallback and a
  device choice in the panel.
- Q: How does the model get onto the machine? → A: A button in the panel downloads it once, with the
  `curl` tool of the system. Where Linux has no `curl`, the panel says so.
- Q: Which languages? → A: Ukrainian by default; English and automatic detection as options.

Settled during specification with a default, because the choice is easy to change later:

- A press shorter than 0.3 s is ignored with a hint, and so is a recording without any sound.
- One recording is limited to 2 minutes; at the limit it ends and is recognised.
- Losing the window focus or minimising the window ends the recording like releasing the button.
- Choices made in the panel are not saved between runs, like all other choices in the viewer.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Write in the Assistant panel (Priority: P1)

The user sees an Assistant panel next to Stats, types a message in Ukrainian or English and sends it
with `Enter` or `Send`. The message appears in the history. Typing does not move the camera.

**Why this priority**: The panel, the history and readable Ukrainian text are the base of everything
else, and they work without a microphone or a model.

**Independent Test**: Start the viewer with a model on the command line, type a sentence with the
letters `ґ є і ї` and `w a s d`, send it: it is in the history, unchanged, and the camera has not moved.

**Acceptance Scenarios**:

1. **Given** a fresh start, **When** the window opens, **Then** the Assistant panel is visible in its
   own column next to Stats.
2. **Given** text in the input field, **When** the user presses `Enter` or `Send`, **Then** the text
   is added to the history and the field is empty and ready for the next message.
3. **Given** an empty field or only spaces, **When** the user presses `Enter`, **Then** nothing is sent.
4. **Given** the input field is active and the pointer is over the Viewport, **When** the user types
   `wasd`, **Then** the letters appear in the field and the camera does not move.
5. **Given** no speech model and no microphone, **When** the user writes messages, **Then** the chat
   works.

---

### User Story 2 - Dictate a message (Priority: P1)

The user holds the microphone button, speaks, and releases it. A moment later the recognised text is
in the input field, where it can be corrected and sent.

**Why this priority**: It is the purpose of the feature: judging recognition quality.

**Independent Test**: With a model installed, hold the button, say a sentence, release; the text
appears in the field with the time it took.

**Acceptance Scenarios**:

1. **Given** a model is installed, **When** the user holds the button, **Then** the panel shows that it
   is recording, with the elapsed time and the sound level.
2. **Given** a recording, **When** the user releases the button, **Then** recording stops and the text
   appears in the input field without being sent.
3. **Given** text in the input field, **When** a transcript arrives, **Then** it is added after that
   text, separated by a space, also when the user is typing at that moment.
4. **Given** a finished transcript, **When** it is shown, **Then** the panel shows the length of the
   phrase and the time the recognition took, and the sent message keeps these values.
5. **Given** a phrase with terms from the vocabulary file, **When** it is recognised, **Then** the terms
   were offered to the recogniser as a hint.
6. **Given** a very short press, or a recording without sound, **When** the button is released,
   **Then** nothing is added and the panel says why.
7. **Given** the button is held, **When** the window loses focus or is minimised, **Then** the
   recording ends as if the button was released.
8. **Given** the model is loading or a phrase is being recognised, **When** the user works with the
   viewer, **Then** the window stays responsive.

---

### User Story 3 - Get and change the model (Priority: P2)

On a new machine the panel explains that voice input needs a model and offers to download it, with
size and source. The user can choose another model to compare quality.

**Why this priority**: Voice input needs a model, but a file can also be put in place by hand.

**Independent Test**: Without a model file, press Download; progress is shown; afterwards voice input
works, also without a network.

**Acceptance Scenarios**:

1. **Given** the chosen model is not installed, **When** the panel is shown, **Then** the microphone
   button is disabled and a Download button names the size and the source.
2. **Given** a running download, **When** the user watches or cancels it, **Then** progress is visible,
   the viewer keeps working, and a later download continues where it stopped.
3. **Given** a download that fails (no network, no space, no `curl`), **When** it ends, **Then** the
   reason is shown and no incomplete file is offered as a model.
4. **Given** several models, **When** the user picks another one, **Then** the next phrase uses it.

---

### User Story 4 - Choose device and language (Priority: P2)

The user picks where recognition runs (a GPU or the CPU) and the language, and compares speed.

**Why this priority**: Sensible defaults exist, so the feature works without it.

**Independent Test**: Recognise the same phrase on each device and compare the displayed times.

**Acceptance Scenarios**:

1. **Given** a machine with a discrete GPU, **When** nothing is chosen, **Then** recognition runs on it.
2. **Given** the chosen GPU cannot be used, **When** a phrase is recognised, **Then** the CPU is used
   and the panel says so with the reason.
3. **Given** another language is chosen, **When** the next phrase is recognised, **Then** it is used;
   with automatic detection the detected language is shown.

### Edge Cases

- There is no microphone, access to it is denied, or it is unplugged while recording.
- The button is released before the microphone has started.
- A phrase is recorded while the previous one is still being recognised.
- The vocabulary file is missing, empty, has comments or Windows line endings, or is too long.
- The model file is damaged, or was put in place by hand under an unknown name.
- The viewer is closed while recording, loading, recognising or downloading.
- The path of the viewer contains non-ASCII characters.

## Requirements *(mandatory)*

### Functional Requirements

**Panel and chat**

- **FR-001**: The viewer MUST show a dockable `Assistant` panel as its own column next to Stats in the
  default layout, with the message history, an input field, a microphone button and a Send button.
- **FR-002**: `Enter` and `Send` MUST add the text of the input field to the history and clear the
  field. Text that is empty after trimming MUST NOT be sent.
- **FR-003**: The history MUST show the user's messages only, and MUST NOT be saved.
- **FR-004**: Keyboard input in the panel MUST NOT move the camera or trigger other shortcuts.
- **FR-005**: The whole UI MUST display Ukrainian and English text, including `ґ є і ї` and the
  apostrophe in its common forms.

**Voice input**

- **FR-006**: Recording MUST run only while the microphone button is held with the mouse. No
  key may start it.
- **FR-007**: The transcript MUST be added to the end of the input field and MUST NOT replace or
  reorder existing text, and MUST NOT be sent automatically.
- **FR-008**: The panel MUST show the state: microphone starting, recording with time and level,
  loading the model, recognising.
- **FR-009**: Presses shorter than 0.3 s and recordings without speech (silence, even noise, a click) MUST be ignored with a hint.
- **FR-010**: Loss of focus, minimising, and the 2 minute limit MUST end the recording; what was
  recorded MUST be recognised.
- **FR-011**: For every phrase the panel MUST show its length and the recognition time; loading the
  model MUST NOT be part of that time.
- **FR-012**: The name of the microphone in use MUST be shown.

**Recognition**

- **FR-013**: Recognition MUST run on this machine; audio MUST NOT be stored or sent anywhere.
- **FR-014**: The user MUST be able to choose a GPU or the CPU. The default is the discrete GPU. If the
  GPU cannot be used, the CPU MUST be used and the reason shown.
- **FR-015**: The user MUST be able to choose Ukrainian (default), English or automatic detection.
  Automatic detection MUST choose between these two languages only.
- **FR-015a**: Russian is not supported. Recognised text MUST NOT contain the letters `ё ъ ы э`, with
  any language setting.
- **FR-016**: Terms from a text file that the user edits by hand MUST be given to the recogniser. A
  change MUST take effect with the next phrase. If the list is too long, the panel MUST say so.
- **FR-017**: Loading and recognition MUST NOT block the window. The model MUST be loaded at the first
  use of voice input, not at startup.

**Model**

- **FR-018**: Models MUST NOT be in the repository. The panel MUST offer to download the chosen model
  and name its size and source; nothing is downloaded without that click.
- **FR-019**: A download MUST show progress, MUST be cancellable, SHOULD continue a partial file, and
  MUST NOT make an incomplete file available as a model.
- **FR-020**: The user MUST be able to choose between several models, including files put in the model
  folder by hand.
- **FR-021**: Without a model, a microphone or a network, everything else MUST work.

**Out of scope**

- **FR-022**: The feature MUST NOT include AI replies, scene control, saved history, keyboard
  shortcuts for recording, or text that appears while the user is still speaking.

### Key Entities

- **Message**: text the user sent, with the voice phrases it was built from.
- **Draft**: the text in the input field, not sent yet.
- **Phrase**: one recording; it has a length, a recognition time, a device, a model and a language.
- **Speech model**: a file with a name, a size and a source; installed or not.
- **Vocabulary**: the user's list of terms, used as a hint for recognition.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: Ukrainian text typed or dictated is displayed without missing characters.
- **SC-002**: With the default model on the discrete GPU of the reference machine, a phrase of 5 to 10
  seconds is recognised in less than 2 seconds after the first phrase.
- **SC-003**: While the model loads and phrases are recognised, no frame of the viewer takes longer than
  250 ms.
- **SC-004**: Without voice use, frame rate and video memory are the same as before the feature.
- **SC-005**: The owner can judge recognition quality: for each phrase the text, time, model and device
  are visible, and model, device, language and vocabulary can be changed without a restart.
- **SC-006**: After one download, voice input works with the network switched off.

## Assumptions

- The reference machine is the Windows 11 laptop of feature 006 (Radeon RX 6800M, integrated Radeon,
  Ryzen 9 5900HX). Linux cannot be tested on it; open Linux checks are listed.
- The system's default microphone is used; choosing another one is done in the system settings.
- The viewer runs from its build tree, as before, so the model folder and the vocabulary file are in
  the repository folder and shared by all builds.
- Recognition on the GPU that renders lowers the frame rate while it runs; this is accepted and measured.
