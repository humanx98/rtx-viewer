# Feature Specification: GPU-to-GPU Frame Path

**Feature Branch**: `005-gpu-frame-path`

**Created**: 2026-11-19

**Status**: Draft

**Input**: User description: "Feature 005: a GPU-to-GPU frame path between the renderer and the viewport. Today every rendered frame travels renderer GPU buffer → CPU-visible memory → viewport GPU buffer, which costs 6–12 ms per frame at typical viewport sizes and caps the frame rate at roughly 80–140 fps regardless of the backend's trace time. When the renderer and the viewport run on the same physical GPU, the frame must be handed over on the GPU without a CPU copy, for every backend (both Vulkan backends and HIPRT); when they run on different GPUs, or when the GPU path is unavailable, the existing CPU path is used unchanged. The GPU path is optional: a startup option and a Stats-panel control force the CPU path, and the Stats panel always shows which frame path is active. The image must be identical through both paths, the measured GPU trace time keeps its scope (the handover is excluded, like the copy today), and switching backend, renderer device or viewport device keeps working, choosing the path again after each change. The RGBA32F frame format and the single-VkInstance rule stay; the renderer and the viewport still own separate logical devices. Out of scope: changing the viewport presentation backend, new image formats, multi-GPU peer transfers."

## Clarifications

### Session 2026-11-20

- Q: Which device pairs and which resources must the GPU path share? → A: The frame pixel
  memory and the synchronisation primitive (semaphore) that orders the renderer's write before
  the viewport's read, for both pairs: Vulkan renderer → Vulkan viewport and HIPRT (HIP)
  renderer → Vulkan viewport. Both pairs are required deliverables, not best effort.
- Q: How is the GPU path controlled? → A: Three separate, layered controls in the Stats panel
  (and matching startup options): (1) **shared frame buffer** between renderer and viewport,
  (2) **shared semaphore** between the renderer's and the viewport's queues, available only
  when (1) is on, (3) **frames in flight** (two frames pipelined, one frame of latency),
  available only when (1) and (2) are on. Defaults: (1) and (2) on when available, (3) off.
- Q: What if the platform claims support but the handover does not work at run time? → A:
  Before any of the three can be enabled, a run-time self-check proves each capability for the
  current device pair (write a known pattern through the shared buffer and read it back;
  signal the shared semaphore from the renderer and wait for it on the viewport with a
  timeout). A capability whose check fails is shown as unavailable with the reason and cannot
  be enabled; the viewer then uses the next lower level (CPU copy / CPU wait / one frame).
- Q: Frame order? → A: With frames in flight off (default), the frame rendered in a loop
  iteration is the one shown in that iteration, as today. With frames in flight on, the viewer
  shows the previous iteration's frame while the next is traced (one frame of latency).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Frames stay on the GPU (Priority: P1)

A user runs the viewer with the renderer and the viewport on the same GPU (the default on a
single-GPU machine and on the dev machine, where both pick the discrete GPU). The rendered
frame reaches the screen without passing through system memory, so the frame rate is bounded
by the backend's trace time and the UI rather than by copying the frame twice per frame. The
image on screen is the same as before.

**Why this priority**: The copy through the CPU is the dominant per-frame cost today (6–12 ms
at typical viewport sizes against a trace time of 0.1–2 ms); removing it is the whole point of
the feature and makes the frame-rate figure meaningful for comparing backends.

**Independent Test**: Start with the default devices and a loaded model; the Stats panel shows
the shared frame buffer and shared semaphore as available and on, `Frame path: GPU`, and the
frame rate rises above the CPU-path figure for the same scene and window size; a scripted
frame dump equals the dump taken with the CPU path forced.

**Acceptance Scenarios**:

1. **Given** the renderer and the viewport run on the same GPU and the self-checks passed,
   **When** a frame is rendered, **Then** the frame is handed to the viewport on that GPU and
   the Stats panel shows `Frame path: GPU`.
2. **Given** the GPU path is active, **When** the user compares a frame dump with one taken
   through the CPU path for the same scene, camera and size, **Then** the two are identical.
3. **Given** the GPU path is active on the cube scene at the default window size,
   **When** the camera is still, **Then** the displayed frame rate is at least three times the
   CPU-path frame rate of the same configuration on the dev machine.
4. **Given** the GPU path is active, **When** the user switches among the three backends,
   **Then** every backend renders through the GPU path (Vulkan → Vulkan and HIP → Vulkan
   handovers) and the images match the CPU-path dumps.
5. **Given** the GPU path is active, **When** the viewport panel is resized, **Then** rendering
   continues at the new size without a visible glitch beyond what the CPU path shows today.

---

### User Story 2 - Layered controls with run-time self-checks (Priority: P2)

The Stats panel has three controls, one under the other: shared frame buffer, shared
semaphore, frames in flight. Each shows whether it is available for the current renderer /
viewport pair (with the reason when it is not) and can only be turned on when the one above
it is on and its own self-check passed. The user can turn any of them off at any time to
compare, or because a driver misbehaves.

**Why this priority**: The handover depends on driver features that may be advertised but
broken; the layered controls plus the self-checks let the user see exactly which part works
and keep a working viewer in every case.

**Independent Test**: Start on a single GPU: all three controls are present, the first two are
available and on, the third is available and off; turn the semaphore off → `Sync: CPU wait`;
turn the buffer off → `Frame path: CPU` and the two lower controls become disabled; start with
`--viewport-gpu` naming the integrated GPU → all three show `unavailable (different GPUs)`.

**Acceptance Scenarios**:

1. **Given** the renderer and the viewport run on different GPUs, **When** the viewer starts,
   **Then** all three controls are shown disabled with `different GPUs` and frames use the CPU
   path.
2. **Given** the viewer runs on one GPU, **When** the self-check of the shared buffer fails
   (read-back pattern wrong or the handover cannot be set up), **Then** the buffer control is
   disabled with the reason, the lower controls too, the CPU path is used, the reason is
   logged once, and no error message interrupts the user.
3. **Given** the shared buffer is on and the semaphore self-check fails (timeout or wrong
   order), **When** the viewer decides the path, **Then** the frame stays on the GPU but the
   ordering uses a CPU wait, the panel shows `Sync: CPU wait (<reason>)`, and the frames-in-
   flight control is disabled.
4. **Given** the shared buffer and semaphore are on, **When** the user turns frames in flight
   on, **Then** from the next idle frame the viewer pipelines two frames, the panel shows
   `Frames in flight: 2`, and turning it off returns to one frame.
5. **Given** any control is changed, **When** a load, a switch or a viewport rebuild is in
   progress, **Then** the controls are disabled and the change applies when the viewer is idle
   again.
6. **Given** the viewer was started with the options that force the CPU path, the CPU wait or
   one frame in flight, **When** it starts, **Then** the corresponding control is off and shows
   `(forced by option)`.

---

### User Story 3 - Switching keeps the right path (Priority: P3)

Every change of backend, renderer device or viewport device repeats the self-checks and
re-decides the three levels for the new pair, so the user never ends up with a stale path or a
stale availability after a switch.

**Why this priority**: Feature 003 made both devices runtime choices; the path must follow
them or the user sees wrong frame-rate figures or a broken image after a switch.

**Independent Test**: Move the viewport to the integrated GPU (all three unavailable, CPU
path), move it back (available again, GPU path on), switch the renderer backend three times
(stays on; HIPRT ↔ Vulkan both pass the checks); the panel is right after every step and the
image is correct.

**Acceptance Scenarios**:

1. **Given** the GPU path is active, **When** the viewport is moved to another GPU, **Then**
   the CPU path is used from the first frame after the rebuild and the panel says so.
2. **Given** the CPU path is active because of different GPUs, **When** the renderer is moved
   to the viewport's GPU (or the viewport to the renderer's), **Then** the self-checks run
   again and the GPU path is used from the first frame after the switch.
3. **Given** any path is active, **When** a backend switch fails and the previous backend is
   restored, **Then** the path and availability of the restored configuration are in effect.
4. **Given** the scripted switch hooks run ten switches in a row with frames in flight on and
   off, **Then** no error occurs, every switch drains the pipelined frame first, and memory use
   after the tenth switch is within 10 % of the first, as in feature 002.

---

### User Story 4 - Measurement scope unchanged (Priority: P3)

The GPU trace time shown for each backend measures the same thing as before — the ray dispatch
only. The handover of the frame to the viewport, whichever path, and the pipelining are
outside the measured time, and the Stats panel shows the frame path next to the trace time so
readings can be compared across runs.

**Why this priority**: The project exists to compare backends; a path change must not move
the goalposts of the measurement.

**Independent Test**: With the camera still on the 1M-triangle model, the trace time of each
backend differs by less than 5 % among the CPU path, the GPU path with one frame and the GPU
path with two frames in flight; the frame rate differs a lot.

**Acceptance Scenarios**:

1. **Given** the same scene and camera, **When** the trace time is read in every mode, **Then**
   the readings agree within 5 % for every backend.
2. **Given** any mode is active, **When** the user reads the Stats panel, **Then** the trace
   time, the frame rate, the frame path, the sync mode and the frames in flight are visible
   together.

---

### Edge Cases

- **Viewport resized while the GPU path is active**: the shared frame(s) are re-created at the
  new size after the pipelined frame (if any) is drained; frames rendered for the old size are
  discarded, not shown stretched.
- **Self-check passes but a later frame fails** (lost device, allocation failure on resize,
  semaphore wait timing out): the viewer drops to the next lower level for the current
  configuration, logs the reason once, marks the control unavailable with `failed: <reason>`
  and continues; the user may retry by changing a device or restarting.
- **Frame dump while the GPU path is active**: the dump hook still writes the exact frame of
  the current iteration (with frames in flight on, the frame shown in that iteration); the
  dump may read the frame back through the CPU for that one frame without changing the path.
- **A control toggled during a load, a switch or a rebuild**: applied when idle again; the
  controls are disabled meanwhile.
- **Frames in flight on, then the backend switches**: the in-flight frame is finished and
  shown (or discarded) before the renderer is destroyed; the new renderer starts with an empty
  pipeline.
- **Window minimised**: no frames are rendered, as today; the path and availability are
  unchanged.
- **Self-check duration**: each check must finish within one second or count as failed
  (timeout reason), so a hanging driver cannot block startup or a switch.

## Requirements *(mandatory)*

### Functional Requirements

**Frame path levels**

- **FR-001**: The viewer MUST support two frame paths from the renderer to the viewport: the
  existing CPU path (renderer memory → CPU-visible memory → viewport memory) and a GPU path in
  which the frame is handed over on the GPU without being copied through system memory. The
  GPU path has three levels, each requiring the previous one: (1) shared frame buffer, (2)
  shared semaphore ordering the renderer's write before the viewport's read (otherwise the
  order is enforced by a CPU wait), (3) frames in flight = 2 (otherwise 1).
- **FR-002**: Levels (1) and (2) MUST be used when the renderer and the viewport run on the
  same physical GPU, their self-checks passed and the user or the startup options did not
  turn them off; level (3) is off unless turned on. Otherwise the next lower level MUST be used
  and the reason shown.
- **FR-003**: Levels (1) and (2) MUST be delivered for every renderer backend with the Vulkan
  viewport: the Vulkan RT pipeline and Vulkan ray query backends (Vulkan → Vulkan handover) and
  the HIPRT backend (HIP → Vulkan handover), sharing the frame pixel memory and a semaphore.
  Level (3) MUST work with every backend that has levels (1) and (2).
- **FR-004**: All modes MUST deliver the same image: a frame dumped in any mode MUST be
  identical to the frame dumped through the CPU path for the same scene, camera and size.
- **FR-005**: The frame stays RGBA32F (four 32-bit floats per pixel, row-major, top row first)
  on both paths; the GPU path MUST NOT convert or quantize it.
- **FR-006**: The levels MUST be decided again (self-checks included) after every backend
  switch, renderer device change or viewport device change, and the shared frame MUST be
  re-created after a resize; the decision MUST take effect on the first frame after the change.
- **FR-006a**: With frames in flight = 1, the frame rendered in a loop iteration is the frame
  presented in that iteration. With frames in flight = 2, the viewer presents the previous
  iteration's frame while tracing the next; any operation that changes the renderer, the
  devices or the frame size MUST first drain the in-flight frame.

**Self-checks**

- **FR-007**: Before a level can be enabled for a renderer / viewport pair, the viewer MUST run
  a self-check for it: level (1) writes a known pattern into a small shared buffer from the
  renderer side and reads it back on the viewport side; level (2) signals the shared semaphore
  from the renderer after a write and waits for it on the viewport side, verifying the write is
  visible afterwards; level (3) is available when (1) and (2) are. A check that fails, errors
  or exceeds one second marks the level unavailable with a reason (`unsupported`, `setup
  failed: <reason>`, `check failed: <reason>`, `timeout`).
- **FR-008**: A failure at run time after a passed self-check (lost device, allocation or wait
  failure) MUST drop the configuration to the next lower level with the reason `failed:
  <reason>`, logged once, without an error message in the Messages panel.

**Control and visibility**

- **FR-009**: The Stats panel MUST show three controls in order — `Shared frame buffer`,
  `Shared semaphore`, `Frames in flight` — each with its availability (`available` or
  `unavailable (<reason>)`) and its state; a control is enabled only when the previous level is
  on and its own check passed; changes apply within one frame when the viewer is idle and the
  controls are disabled during a load, a switch or a viewport rebuild.
- **FR-010**: The Stats panel MUST always show the active configuration: `Frame path: GPU` or
  `Frame path: CPU (<reason>)`, `Sync: semaphore` or `Sync: CPU wait (<reason>)`, and `Frames in
  flight: 1|2`, with `(forced by option)` when a startup option fixed it.
- **FR-011**: Startup options (and environment variables, lower priority, conventions of
  feature 003) MUST select the policy for the run: `--frame-path auto|cpu|gpu`, `--frame-sync
  auto|cpu|semaphore`, `--frames-in-flight 1|2`. `auto` applies FR-002; `cpu` / `1` force the
  lower level; `gpu` / `semaphore` / `2` require the level and make startup fail with the
  reason when its self-check does not pass (for scripted checks).
- **FR-012**: Every availability decision and every fallback MUST be logged once per
  configuration with its reason.

**Measurement and architecture**

- **FR-013**: The measured GPU trace time MUST keep its scope (the ray dispatch only); the
  handover to the viewport, the self-checks and the pipelining MUST be outside the measured
  time for every backend.
- **FR-014**: The renderer and the viewport MUST keep their own logical devices and the single
  Vulkan instance per process; the GPU path shares exactly the frame pixel memory (one buffer,
  or two with frames in flight) and the semaphore(s) ordering the handover, and nothing else.
- **FR-015**: The CPU path MUST remain fully functional and selectable; no behaviour of
  features 001–004 changes when the CPU path is active.
- **FR-016**: The scripted hooks of features 002–004 (frame dump, switch tests, stats log)
  MUST work in every mode; the stats log line MUST state the frame path, the sync mode and the
  frames in flight.

**Out of scope**

- **FR-017**: The feature MUST NOT include: a different presentation backend, new frame
  formats, transfers between two different GPUs other than through the CPU path, more than two
  frames in flight, or changes to the image definition.

### Key Entities

- **Interop level**: one of `SharedBuffer`, `SharedSemaphore`, `FramesInFlight`, each with an
  availability (`available`, `unavailable: <reason>`) from the self-check and a user state
  (on / off / forced by option). Levels are ordered; a level is effective only when all lower
  levels are effective.
- **Frame configuration**: the effective triple (frame path GPU/CPU, sync semaphore/CPU wait,
  frames in flight 1/2) for the current backend, renderer device and viewport device, with the
  reasons; shown in the Stats panel and the stats log.
- **Shared frame**: the RGBA32F frame memory the renderer writes and the viewport reads on the
  GPU path (one, or two with frames in flight), with the shared semaphore(s); re-created on
  resize; owned by the viewport side so that it survives renderer switches.
- **Self-check**: a bounded (≤ 1 s) probe of one level for one device pair, producing
  available / unavailable with a reason; re-run after every device or backend change.
- **Frame-path policy**: the pure rule mapping (same GPU?, availabilities, user states, startup
  options) to the frame configuration and its reasons; unit tested.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On the dev machine with the cube scene at the default window size, the frame rate
  through the GPU path (levels 1 + 2) is at least 3× the frame rate through the CPU path for
  each backend; with frames in flight = 2 it is not lower than with 1.
- **SC-002**: For the reference cube, the 1M-triangle model and a two-object scene, frame dumps
  in every mode are identical to the CPU-path dump for every backend.
- **SC-003**: With the camera still on the 1M-triangle model, each backend's trace time differs
  by less than 5 % among the modes.
- **SC-004**: Ten consecutive backend switches and ten viewport device changes through the
  scripted hooks complete without an error in every mode, with memory use after the tenth
  within 10 % of the first.
- **SC-005**: Every configuration that works today keeps working: with the CPU path forced, all
  scripted checks of features 001–004 pass unchanged.
- **SC-006**: The three controls and the active configuration are visible in the Stats panel
  at all times and reflect a device change or a toggle within one frame; a failing self-check
  never takes longer than one second to report.
- **SC-007**: On the dev machine both handovers (Vulkan → Vulkan and HIP → Vulkan) pass the
  self-checks and run the GPU path with a shared semaphore.

## Assumptions

- The dev machine's discrete GPU is visible to both Vulkan and HIP, and the viewport defaults
  to the renderer's GPU (feature 003), so the GPU path is the default case there; the integrated
  GPU gives the different-GPU case for testing.
- Memory and semaphores can be shared between two logical devices on the same physical GPU,
  and between HIP and Vulkan on the same GPU, on the Linux/ROCm/Mesa stack of the dev machine;
  the self-checks exist precisely because a platform may advertise this and still fail.
- The project constitution (Principle III) reserves this feature as an optional, later phase
  with the CPU path as the fallback and outside the measured time; the plan records the
  wording change needed in that principle ("MUST NOT share GPU resources" → "share only the
  frame handover when the GPU path is active").
- "Identical" images mean bit-identical RGBA32F frames: every mode shows the same rendered
  buffer; no resampling or conversion happens on any path.
- The frame-rate figure is the existing FPS counter of the Stats panel (frames presented per
  second).
- Frames in flight = 2 is an optional optimisation worth roughly 10–25 % on this viewer (the
  CPU part of a frame is small); it is included because the user asked for it as a control.
