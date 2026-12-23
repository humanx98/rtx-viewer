# Feature Specification: Ordinary Sentences in the Assistant (Simple Mode)

**Feature Branch**: `011-language-model` | **Created**: 2026-12-23 | **Status**: Implemented

**Input**: Ordinary Ukrainian sentences in the Assistant chat, written or dictated, are turned into scene
operations by a language model on the user's machine. Each message is handled alone.

**Terms**: *mesh*, *instance* and *object* as in [feature 010](../010-scene-commands/spec.md). A *sentence* is
a message that does not start with `/`. The *model* is the language model, unless "3D model" is written.

## User Scenarios & Testing

### User Story 1 - Change the scene with a sentence (Priority: P1)

The user writes "Підніми чайник на 0,75 і поверни його на 45 градусів". The scene changes, and the chat
shows which commands were understood.

**Why this priority**: it is the purpose of the feature and of the project.

**Independent Test**: with an installed model, send the test phrases and compare the scene and the shown
commands with what was meant.

**Acceptance Scenarios**:

1. **Given** `teapot_1`, **When** the user sends "Підніми чайник на 0,75", **Then** it moves up by 0.75 and the
   chat shows `/move teapot_1 0 0.75 0` with its result.
2. **Given** an empty scene, **When** the user sends "Додай куб і Люсі, куб зменш удвічі", **Then** both are
   added, only the cube is smaller, and the chat shows three commands in this order.
3. **Given** a loaded mesh, **When** the user asks for one more of it, **Then** an instance is added and nothing
   is loaded again.
4. **Given** the first sentence since the start, **When** it is sent, **Then** the chat shows that the model is
   loading, the window stays usable, and the sentence is carried out afterwards.
5. **Given** any installed or missing model, **When** a message starts with `/`, **Then** it works as in
   feature 010, at once and without the model.

---

### User Story 2 - Nothing happens that was not meant (Priority: P1)

**Why this priority**: a wrong change, above all a wrong delete, is worse than not being understood.

**Independent Test**: send requests that are impossible, name unknown objects or are unclear.

**Acceptance Scenarios**:

1. **Given** any scene, **When** the user sends "Зроби куб червоним", **Then** nothing changes and the chat says
   that this is not possible and what is.
2. **Given** a scene without a dragon, **When** the user sends "Видали дракона", **Then** nothing changes.
3. **Given** a sentence that did several things, **When** the user sends `/undo` once, **Then** all of them are
   taken back.
4. **Given** three operations of which the second fails, **When** they are carried out, **Then** the first stays,
   the third is not tried, and the chat says so and that `/undo` takes the first back.

---

### User Story 3 - Get the model (Priority: P2)

**Independent Test**: start without `models/llm` and `models/llama.cpp`, press the button, send a sentence.

**Acceptance Scenarios**:

1. **Given** no model, **When** the user sends a sentence, **Then** the chat says that a model is needed, the
   panel offers to download it with its size and source, and commands with `/` still work.
2. **Given** a running download, **When** it is cancelled or interrupted, **Then** a later one continues it.
3. **Given** another GGUF file in `models/llm`, **When** the user opens the model settings, **Then** it can be
   chosen.

---

### User Story 4 - The model takes memory only while it is used (Priority: P2)

**Acceptance Scenarios**:

1. **Given** a started model, **When** no sentence is sent for five minutes, **Then** its process ends and its
   memory is free; the next sentence starts it again.
2. **Given** a started model, **When** the viewer is closed, crashes or is ended in the Task Manager, **Then** the
   model process ends too.

### Edge Cases

- A second sentence while the model works; a command with `/` while the model works.
- The model file is missing, has the wrong size, or is damaged with the right size.
- The chosen port is taken by another program before the server can open it.
- The server crashes or hangs, while it loads or while it answers.
- Video memory runs out.
- Two viewers at the same time, each with its own model process.
- Rendering is paused; the window is minimised; a 3D model is loading; the backend is being switched.
- The scene has thousands of instances, or names in Ukrainian and with spaces.
- The answer has an unknown operation, a number that is not finite, or is cut off.
- "Undo" inside a sentence; more than 100 changes.

## Requirements

### Sentences

- **FR-001**: A message that does not start with `/` MUST be given to the model together with the available
  operations, the names of the meshes and instances in the scene and the names of the loadable 3D models, and
  with nothing else: no earlier messages, positions or files.
- **FR-002**: The model MUST answer only with a list of operations or with the statement that it cannot, with
  one of three reasons: an unknown object, something that is not an operation, or an unclear message. The
  viewer writes every text that the user sees.
- **FR-003**: All operations of feature 010 MUST be reachable by a sentence. The model has no operation that a
  user of text commands does not have.
- **FR-004**: The answer MUST be checked like the input of a user. An answer that is not understood completely
  MUST change nothing. This includes a message of which only a part is possible.
- **FR-005**: The chat MUST show every operation as the text command that does the same, with its result.
- **FR-006**: "Add" MUST load a 3D model that is not loaded and add an instance of one that is.
- **FR-007**: Within one message, operations MUST be able to refer to the instance that was added last.
- **FR-008**: Where an instance is needed and the name of a mesh with exactly one instance is given, that
  instance MUST be taken. With several instances nothing MUST be chosen.

### Several operations

- **FR-009**: The operations of one message MUST run in their order, with no other operation between them.
- **FR-010**: The first failure MUST end the message: earlier operations stay, later ones are not tried, and the
  answer names all three parts.
- **FR-011**: One `/undo` MUST take back everything one message changed. The answer names the number of changes.

### Waiting

- **FR-012**: The user interface MUST NOT wait for the model. The panel MUST show the states loading and
  thinking, with the elapsed time, and offer to stop.
- **FR-013**: While a sentence is being worked on, another sentence MUST NOT be sent: it stays in the input
  field with an explanation. Commands with `/` are run at once.
- **FR-014**: An answer that takes longer than 60 s, or loading that takes longer than 180 s, MUST end the
  process with an error. The next sentence starts it again.
- **FR-015**: Everything MUST also work while rendering is paused, without resuming it.

### Process

- **FR-016**: The model process MUST start with the first sentence that needs it, without a window, and MUST end
  after 5 minutes without a sentence, with a button in the settings, and when another model or device is chosen.
- **FR-017**: It MUST NOT outlive the viewer after closing, a crash or a kill.
- **FR-018**: It MUST accept connections from this machine only, with a key that is new at every start. A taken
  port MUST NOT be a failure for the user.
- **FR-019**: When the GPU cannot load the model, the CPU MUST be used and the panel MUST say so.

### Model files

- **FR-020**: `llama-server` and the recommended model MUST be offered for download in the panel, with size and
  source, checked by SHA-256, and usable only when complete.
- **FR-021**: The user MUST be able to choose between the known models and every other `*.gguf` file in
  `models/llm`, and between the discrete GPU, other GPUs and the CPU.

## Success Criteria

- **SC-001**: At least 85 % of the 50 test phrases lead to the meant result in the real viewer, and no phrase
  deletes something that was not meant.
- **SC-002**: Half of the phrases are answered within 1.5 s on the RX 6800M once the model is loaded.
- **SC-003**: The model takes at most half of the 12 GB of video memory.
- **SC-004**: No model process is left 5 s after the viewer ended, in each of the three ways.
- **SC-005**: Before the first sentence and after the idle time, the viewer uses no more memory than without this
  feature.

## Assumptions and Scope

- Directions are those of the scene and not of the camera: right is +X, up is +Y, towards the viewer is +Z. The
  model does not know where the camera is.
- Out of scope, for feature 012 (Smart mode): history ("її", "ще трохи"), reading positions and sizes before
  acting ("постав чайник на куб"), and answers in the model's own words. The interface to the model takes a list
  of messages, so that this needs no other process or protocol.
- Out of scope: redo, colours, materials, light, the camera.
- Linux is implemented but cannot be tested on this machine.
