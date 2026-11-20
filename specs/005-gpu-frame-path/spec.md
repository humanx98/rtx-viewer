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
- Q: Must the frame rendered in a loop iteration be the one shown in that iteration, or may
  the GPU path pipeline with one frame of latency? → A: Strict, same frame (recommended
  default, not contradicted): the GPU path keeps today's semantics; no added latency.
- Q: What form does the startup option take? → A: `--frame-path auto|cpu|gpu` (environment
  `RTX_VIEWER_FRAME_PATH`): `auto` is the default rule, `cpu` forces the CPU path, `gpu`
  requires the GPU path and fails startup with the reason when it cannot be established (for
  scripted checks). Recommended default, not contradicted.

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
`Frame path: GPU` and the frame rate rises above the CPU-path figure for the same scene and
window size; a scripted frame dump equals the dump taken with the CPU path forced.

**Acceptance Scenarios**:

1. **Given** the renderer and the viewport run on the same GPU, **When** a frame is rendered,
   **Then** the frame is handed to the viewport on that GPU and the Stats panel shows
   `Frame path: GPU`.
2. **Given** the GPU path is active, **When** the user compares a frame dump with one taken
   through the CPU path for the same scene, camera and size, **Then** the two are identical.
3. **Given** the GPU path is active on the cube scene at the default window size,
   **When** the camera is still, **Then** the displayed frame rate is at least three times the
   CPU-path frame rate of the same configuration on the dev machine.
4. **Given** the GPU path is active, **When** the user switches among the three backends,
   **Then** every backend renders through the GPU path and the images match the CPU-path dumps.
5. **Given** the GPU path is active, **When** the viewport panel is resized, **Then** rendering
   continues at the new size without a visible glitch beyond what the CPU path shows today.

---

### User Story 2 - Fallback, indication and manual override (Priority: P2)

When the renderer and the viewport run on different GPUs, or the GPU path cannot be established
for the current pair of devices, the viewer keeps working through the CPU path and says so. The
user can also force the CPU path at startup or from the Stats panel, for example to compare
the two or to work around a driver problem.

**Why this priority**: The CPU path is the guarantee that every configuration keeps working;
visibility of the active path is what makes frame-rate numbers interpretable.

**Independent Test**: Start with `--viewport-gpu` naming the integrated GPU: the Stats panel
shows `Frame path: CPU` with the reason `different GPUs`; start with the force-CPU option on a
single GPU: `Frame path: CPU (forced)`; toggle the Stats-panel control: the path changes within
one frame and rendering continues.

**Acceptance Scenarios**:

1. **Given** the renderer and the viewport run on different GPUs, **When** the viewer starts,
   **Then** frames use the CPU path and the Stats panel shows `Frame path: CPU` with the reason.
2. **Given** the viewer was started with the force-CPU option, **When** both run on the same
   GPU, **Then** the CPU path is used and the panel shows `Frame path: CPU (forced)`.
3. **Given** the GPU path is active, **When** the user turns on the Stats-panel "force CPU path"
   control, **Then** the next frame uses the CPU path, the panel updates, and turning the
   control off returns to the GPU path.
4. **Given** the GPU path cannot be set up for the current device pair (for example the
   backend or driver does not support the handover), **When** the renderer is created,
   **Then** the viewer falls back to the CPU path for that configuration, shows the reason in
   the panel, logs it once, and no error dialog or message interrupts the user.

---

### User Story 3 - Switching keeps the right path (Priority: P3)

Every change of backend, renderer device or viewport device re-decides the frame path for the
new pair, so the user never ends up with a stale path after a switch.

**Why this priority**: Feature 003 made both devices runtime choices; the path must follow
them or the user sees wrong frame-rate figures or a broken image after a switch.

**Independent Test**: Move the viewport to the integrated GPU (path becomes CPU), move it back
(path becomes GPU), switch the renderer backend three times (path stays GPU); the panel is
right after every step and the image is correct.

**Acceptance Scenarios**:

1. **Given** the GPU path is active, **When** the viewport is moved to another GPU, **Then**
   the CPU path is used from the first frame after the rebuild and the panel says so.
2. **Given** the CPU path is active because of different GPUs, **When** the renderer is moved
   to the viewport's GPU (or the viewport to the renderer's), **Then** the GPU path is used from
   the first frame after the switch.
3. **Given** any path is active, **When** a backend switch fails and the previous backend is
   restored, **Then** the path of the restored configuration is in effect.
4. **Given** the scripted switch hooks run ten switches in a row, **Then** no error occurs and
   memory use after the tenth switch is within 10 % of the first, as in feature 002.

---

### User Story 4 - Measurement scope unchanged (Priority: P3)

The GPU trace time shown for each backend measures the same thing as before — the ray dispatch
only. The handover of the frame to the viewport, whichever path, is outside the measured time,
and the Stats panel shows the frame path next to the trace time so readings can be compared
across runs.

**Why this priority**: The project exists to compare backends; a path change must not move
the goalposts of the measurement.

**Independent Test**: With the camera still on the 1M-triangle model, the trace time of each
backend differs by less than 5 % between the GPU path and the CPU path; the frame rate
differs a lot.

**Acceptance Scenarios**:

1. **Given** the same scene and camera, **When** the trace time is read through both paths,
   **Then** the readings agree within 5 % for every backend.
2. **Given** the GPU path is active, **When** the user reads the Stats panel, **Then** the
   trace time, the frame rate and the frame path are all visible together.

---

### Edge Cases

- **Viewport resized while the GPU path is active**: the shared frame is re-created at the new
  size; frames rendered for the old size are discarded, not shown stretched.
- **Renderer and viewport on the same GPU but through different APIs** (HIPRT renderer, Vulkan
  viewport): the GPU path must still work; if the platform cannot provide the handover for this
  pair, the fallback of User Story 2 applies with a reason naming the pair.
- **Frame dump while the GPU path is active**: the dump hook still writes the exact frame
  (the dump may read the frame back through the CPU for that one frame; this does not count as
  the CPU path being active).
- **Force-CPU toggled during a load or a switch**: the change applies when the viewer is idle
  again; the control is disabled meanwhile, like the other controls.
- **Driver rejects the handover after it was established** (lost device, allocation failure on
  resize): the viewer falls back to the CPU path for the current configuration with a logged
  reason, exactly like a setup failure.
- **Window minimised**: no frames are rendered, as today; the path is unchanged.

## Requirements *(mandatory)*

### Functional Requirements

**Frame path**

- **FR-001**: The viewer MUST support two frame paths from the renderer to the viewport: the
  existing CPU path (renderer memory → CPU-visible memory → viewport memory) and a GPU path in
  which the frame is handed over on the GPU without being copied through system memory. On
  both paths the frame rendered in a loop iteration is the frame presented in that iteration
  (no pipelining, no added latency).
- **FR-002**: The GPU path MUST be used when the renderer and the viewport run on the same
  physical GPU, the handover is available for the backend in use, and the CPU path is not forced;
  otherwise the CPU path MUST be used.
- **FR-003**: The GPU path MUST be delivered for every renderer backend with the Vulkan
  viewport: the Vulkan RT pipeline and Vulkan ray query backends (Vulkan → Vulkan handover) and
  the HIPRT backend (HIP → Vulkan handover). Both handovers share the frame pixel memory and a
  synchronisation primitive (semaphore). The runtime fallback of FR-002 covers only machines or
  driver states where a handover cannot be established, with a stated reason.
- **FR-004**: Both paths MUST deliver the same image: a frame dumped through the GPU path MUST
  be identical to the frame dumped through the CPU path for the same scene, camera and size.
- **FR-005**: The frame stays RGBA32F (four 32-bit floats per pixel, row-major, top row first)
  on both paths; the GPU path MUST NOT convert or quantize it.
- **FR-006**: The frame path MUST be decided again after every backend switch, renderer device
  change or viewport device change, and after a resize of the frame, and the decision MUST take
  effect on the first frame after the change.

**Control and visibility**

- **FR-007**: A startup option `--frame-path auto|cpu|gpu` (environment variable
  `RTX_VIEWER_FRAME_PATH`, lower priority, conventions of feature 003) MUST select the policy for
  the run: `auto` (default) applies FR-002, `cpu` forces the CPU path, `gpu` requires the GPU
  path and makes startup fail with the reason when it cannot be established.
- **FR-008**: The Stats panel MUST offer a control that forces the CPU path at run time;
  changing it takes effect within one frame when the viewer is idle and is disabled while a
  load, a switch or a viewport rebuild is in progress.
- **FR-009**: The Stats panel MUST always show the active frame path as `Frame path: GPU`,
  `Frame path: CPU (forced)` or `Frame path: CPU (<reason>)`, with reasons at least for
  `different GPUs` and for a handover that is unavailable or failed.
- **FR-010**: A fallback to the CPU path MUST be logged once per configuration with its reason
  and MUST NOT produce an error message in the Messages panel or interrupt rendering.

**Measurement and architecture**

- **FR-011**: The measured GPU trace time MUST keep its scope (the ray dispatch only); the
  handover to the viewport, on either path, MUST be outside the measured time for every
  backend.
- **FR-012**: The renderer and the viewport MUST keep their own logical devices and the single
  Vulkan instance per process; the GPU path shares exactly two things, the frame pixel memory
  and the semaphore that orders the renderer's write before the viewport's read, and nothing
  else.
- **FR-013**: The CPU path MUST remain fully functional and selectable; no behaviour of
  features 001–004 changes when the CPU path is active.
- **FR-014**: The scripted hooks of features 002–004 (frame dump, switch tests, stats log)
  MUST work with either path; the stats log line MUST state the active path.

**Out of scope**

- **FR-015**: The feature MUST NOT include: a different presentation backend, new frame
  formats, transfers between two different GPUs other than through the CPU path, or changes to
  the image definition.

### Key Entities

- **Frame path**: the way a frame travels from the renderer to the viewport: `GPU` or `CPU`,
  with, for `CPU`, a cause (`forced`, `different GPUs`, `unavailable: <reason>`, `failed:
  <reason>`). Decided per configuration (backend, renderer device, viewport device, force flag).
- **Shared frame**: the RGBA32F frame memory the renderer writes and the viewport reads on the
  GPU path, with the synchronisation that orders the write before the read; re-created on
  resize; owned by the viewport side so that it survives renderer switches.
- **Frame-path policy**: the pure rule that maps (same GPU?, handover available?, forced?) to a
  path and a reason; unit tested.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On the dev machine with the cube scene at the default window size, the frame rate
  through the GPU path is at least 3× the frame rate through the CPU path for each backend.
- **SC-002**: For the reference cube, the 1M-triangle model and a two-object scene, frame dumps
  through the GPU path and the CPU path are identical for every backend.
- **SC-003**: With the camera still on the 1M-triangle model, each backend's trace time differs
  by less than 5 % between the two paths.
- **SC-004**: Ten consecutive backend switches and ten viewport device changes through the
  scripted hooks complete without an error on either path, with memory use after the tenth
  within 10 % of the first.
- **SC-005**: Every configuration that works today keeps working: with the CPU path forced, all
  scripted checks of features 001–004 pass unchanged.
- **SC-006**: The active frame path is visible in the Stats panel at all times and changes
  within one frame of a device change or of the force-CPU control.

## Assumptions

- The dev machine's discrete GPU is visible to both Vulkan and HIP, and the viewport defaults
  to the renderer's GPU (feature 003), so the GPU path is the default case there; the integrated
  GPU gives the different-GPU case for testing.
- Memory and synchronisation primitives can be shared between two logical devices on the same
  physical GPU, and between HIP and Vulkan on the same GPU, on the Linux/ROCm/Mesa stack of the
  dev machine; where a pair does not support it, the fallback rule covers it.
- The project constitution (Principle III) already reserves this feature as an optional, later
  phase with the CPU path as the fallback and outside the measured time; the plan records the
  wording change needed in that principle ("MUST NOT share GPU resources" → "share only the
  frame handover when the GPU path is active").
- "Identical" images mean bit-identical RGBA32F frames: both paths show the same rendered
  buffer; no resampling or conversion happens on either path.
- The frame-rate figure is the existing FPS counter of the Stats panel (frames presented per
  second).
