# Feature Specification: Vulkan Ray Query Backend and Runtime Backend Switching

**Feature Branch**: `002-vulkan-ray-query-backend` (spec directory; no git branch created)

**Created**: 2026-11-18

**Status**: Draft

**Input**: User description: "Second feature: a Vulkan ray query backend (VK_KHR_ray_query, ray tracing from a compute shader) as a second implementation of the existing Renderer interface, producing the same normals image as the Vulkan RT pipeline backend for the same scene and camera. The UI gets a backend selector that lists both backends and lets the user switch between them at runtime without restarting the application: the current renderer is destroyed, the new one is created on the same automatically chosen GPU, all scene objects are re-added, and rendering continues from the same camera. The Stats panel shows the GPU trace time of the active backend in the same units and with the same measurement scope (ray dispatch only) for both backends, so the two can be compared. A backend that the GPU does not support is listed but disabled with the reason. Out of scope: GPU selection by the user, HIPRT, object editing/removal, showing both backends side by side."

## Clarifications

### Session 2026-11-18

- Q: Which backend is active at startup? → A: The Vulkan RT pipeline backend when the GPU supports it; otherwise the first supported backend in the list; if none is supported, the viewer starts in the existing "rendering not available" state.
- Q: What happens to the scene if the switch to the new backend fails? → A: The viewer reports the failure in Messages, keeps the scene and camera, and switches back to the previous backend; if that also fails, it enters the "rendering not available" state with the scene kept.
- Q: Are the backends expected to produce bit-identical images? → A: No; pixel values may differ within floating-point tolerance, and the acceptance check is a per-pixel comparison with a tolerance, not an exact match.
- Q: May a backend switch stall the window while the scene is rebuilt for the new backend? → A: Yes; the switch runs to completion before the next frame, so the window may freeze for up to a few seconds on big scenes. The "Switching to <backend>…" indication is drawn before the stall and the UI does not need to redraw during it.
- Q: How is the "same image" check between the backends carried out? → A: Scripted: the backend can be chosen from the command line or environment at startup, a frame is dumped with each backend through the existing frame-dump hook, and a script under `tests/` compares the two dumps and reports the pixel statistics. No comparison mode in the UI.
- Q: Should the Stats panel keep showing the last trace time of the previous backend after a switch? → A: No; only the active backend's numbers are shown, and the user compares by switching back and forth.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Render with the ray query backend (Priority: P1)

A user opens an OBJ model and views it rendered by the Vulkan ray query backend. The image shows
the same world-space surface normals, from the same camera, as the existing Vulkan RT pipeline
backend: the same shapes, the same colors on the same faces, the same background. Everything the
viewer already does (open files, orbit and move the camera, see the render time) works unchanged
with this backend.

**Why this priority**: The project exists to compare ray tracing backends on identical scenes.
A second backend that renders the same reference output is the first point where a comparison
is possible at all; without it the selector and the comparison have nothing to show.

**Independent Test**: Start the viewer with the ray query backend active, open
`tests/data/cube.obj`, and confirm the cube looks the same as with the RT pipeline backend
(+X face red-ish, +Y green-ish, +Z blue-ish, same background, same framing). Open a large model
and move the camera: the image updates continuously and the Stats panel shows a render time.

**Acceptance Scenarios**:

1. **Given** the ray query backend is active and the scene is empty, **When** the viewport is
   shown, **Then** it shows only the background color, identical to the RT pipeline backend.
2. **Given** the ray query backend is active, **When** the user opens a valid OBJ file, **Then**
   the model appears centered and normalized, colored by world-space normal, as it would with
   the RT pipeline backend.
3. **Given** the same scene and camera, **When** a frame is rendered by each backend, **Then**
   at least 99.9% of the pixels agree between the two images within a tolerance of 2/255 per
   channel, and no pixel differs by more than 8/255 per channel.
4. **Given** the ray query backend is active, **When** the user orbits and moves the camera,
   **Then** the view updates continuously, with the same controls and speed as before.
5. **Given** the ray query backend is active, **When** a file fails to load, **Then** the error
   is reported and the scene stays unchanged, exactly as with the RT pipeline backend.

---

### User Story 2 - Switch backends at runtime (Priority: P2)

With a scene loaded, the user picks a different backend in a selector in the UI. The viewer
switches to it without restarting: the same objects are still there, the camera does not move,
and the viewport continues to show the scene, now rendered by the chosen backend. The selector
also shows which backends the GPU cannot run, and why.

**Why this priority**: Comparing backends by eye and by numbers requires switching between them
on the same scene and viewpoint; restarting the application and reloading models would make the
comparison slow and error-prone.

**Independent Test**: Load a model, note the camera view, switch the backend in the selector:
the image is visually unchanged (within tolerance), the object count is unchanged, the Stats
panel names the new backend, and the switch completes within a few seconds for a 1M-triangle
scene. Switch back and forth several times without errors.

**Acceptance Scenarios**:

1. **Given** the viewer is running, **When** the user looks at the UI, **Then** a backend
   selector lists every known backend by name, marks the active one, and shows unsupported
   backends as disabled with a short reason (for example, the missing capability).
2. **Given** a scene with one or more objects is displayed, **When** the user selects another
   supported backend, **Then** within a short, visible transition the viewport shows the same
   scene from the same camera rendered by the new backend, the object count is unchanged, and
   the Stats panel shows the new backend's name.
3. **Given** the user has moved the camera, **When** the backend is switched, **Then** the camera
   position and orientation are exactly the same before and after the switch.
4. **Given** the user has just selected another backend, **When** the switch starts, **Then** the
   viewport shows a "Switching to <backend>…" indication on the frame before the rebuild; the
   window may then stall until the switch finishes, after which rendering resumes with the new
   backend.
5. **Given** the user selects the backend that is already active, **When** the selection is
   confirmed, **Then** nothing changes and no switch happens.
6. **Given** the switch to the new backend fails, **When** the failure occurs, **Then** a message
   names the backend and the reason, the scene and camera are kept, and the previous backend is
   active again.
7. **Given** a model is loading, **When** the user looks at the selector, **Then** it is disabled
   until the load finishes.
8. **Given** the user switches backends ten times in a row on a loaded scene, **When** the last
   switch completes, **Then** the scene renders correctly and no error message appeared.

---

### User Story 3 - Compare render times between backends (Priority: P3)

The user reads the GPU trace time in the Stats panel, switches backends, and reads it again.
Both numbers describe the same thing — the GPU time spent tracing the rays of one frame, in
milliseconds — so the user can compare the two backends on the same scene and viewpoint.

**Why this priority**: The comparison of render times is the purpose of the project; it depends
on Stories 1 and 2 being in place.

**Independent Test**: Load a 1M-triangle model, hold the camera still, read the average trace
time with each backend. Confirm both are labeled with their backend name, use milliseconds with
two decimals, and that each is stable within ±10% of its median over ten readings.

**Acceptance Scenarios**:

1. **Given** either backend is active, **When** frames are rendered, **Then** the Stats panel
   shows `GPU trace time (avg 0.5 s)` in milliseconds and the FPS, labeled with the active
   backend's name, exactly as in the first feature.
2. **Given** the backend was just switched, **When** the Stats panel updates, **Then** the
   displayed average contains only samples from the new backend (no mixing with the previous
   backend's samples).
3. **Given** the same scene and camera, **When** the user compares the two backends, **Then** the
   measured time of each covers only its ray dispatch: one-time scene preparation, the frame
   transfer to the display, and UI drawing are excluded for both.

---

### Edge Cases

- **GPU supports only one backend**: the selector shows the other backend disabled with the
  reason; switching is impossible and the active backend keeps rendering.
- **GPU supports no backend**: the existing "Ray traced rendering is not available" state is
  kept; the selector lists both backends disabled with their reasons.
- **Switch while loading**: the selector is disabled during a load; a switch cannot start until
  the load finishes.
- **Open file during a switch**: File → Open is disabled during a switch.
- **Switch with an empty scene**: works like any other switch; the new backend renders the
  background.
- **Switch with a very large scene**: the switch rebuilds the scene for the new backend; the
  window shows the "Switching…" indication and then stalls until the rebuild is done (SC-002
  bounds the stall).
- **Resize during a switch**: the window does not react while the switch runs; the resize is
  applied on the first frame after the switch and rendering continues at the new size.
- **Failure when re-adding objects to the new backend** (for example, out of GPU memory): treated
  as a failed switch (Story 2, scenario 6).
- **Repeated switching**: ten switches in a row must not leak memory noticeably or leave stale
  state (scenario 8).

## Requirements *(mandatory)*

### Functional Requirements

**Second backend**

- **FR-001**: The viewer MUST provide a second rendering backend, "Vulkan ray query", that
  renders the scene as world-space surface normals through the same backend interface as the
  Vulkan RT pipeline backend, so that the application, scene, camera and viewport code is
  unchanged.
- **FR-002**: For the same scene and camera, the ray query backend MUST produce an image that
  matches the RT pipeline backend's image: at least 99.9% of pixels within 2/255 per channel and
  no pixel beyond 8/255 per channel. The pixel meaning (flat world-space normal mapped to RGB,
  background 0.1 gray, alpha 1.0, both faces hit, no normal flipping) is the one fixed in the
  first feature and MUST be identical for both backends.
- **FR-003**: The ray query backend MUST produce its frame in the same RGBA32F buffer format and
  through the same frame transfer path as the RT pipeline backend, with no conversion.
- **FR-004**: The ray query backend MUST measure the GPU time of its ray dispatch only, with GPU
  timestamps, in the same units and with the same exclusions (scene preparation, frame
  transfer, UI) as the RT pipeline backend.
- **FR-005**: The ray query backend MUST state its own device requirements, so that the device
  policy can tell whether a GPU supports it, and MUST be creatable and destroyable at runtime on
  the automatically chosen GPU.

**Backend selector**

- **FR-006**: The UI MUST show a backend selector listing every known backend by display name,
  in a fixed order (RT pipeline first, ray query second), marking the active backend.
- **FR-007**: A backend that the chosen GPU cannot run MUST be listed but disabled, with a short
  reason (the missing capability or extension) visible next to it or in a tooltip.
- **FR-008**: Selecting a supported, non-active backend MUST start a switch; selecting the active
  backend MUST do nothing.
- **FR-009**: The selector MUST be disabled while a model is loading and while a switch is in
  progress.

**Switching**

- **FR-010**: A switch MUST destroy the current backend, create the selected backend on the same
  GPU, re-add every scene object with its current placement, and resume rendering from the
  current camera, without restarting the application.
- **FR-011**: When a switch starts, the viewport MUST show a "Switching to <backend>…"
  indication over the last image for at least one frame before the rebuild begins. The rebuild
  itself MAY block the window (no event handling or redraw) until it completes; no camera input
  or file dialog can be processed during that time.
- **FR-012**: The camera, the scene contents, and the object count MUST be identical before and
  after a switch.
- **FR-013**: If the switch fails at any step, the viewer MUST report "Failed to switch to
  <backend>: <reason>" in Messages, keep the scene and camera, and restore the previous backend.
  If restoring also fails, it MUST enter the "rendering not available" state with the scene
  kept and both failures reported.
- **FR-014**: At startup the active backend MUST be the RT pipeline backend when the GPU supports
  it, otherwise the first supported backend in the list; with no supported backend the viewer
  MUST behave as in the first feature's "no capable GPU" case.

**Statistics**

- **FR-015**: The Stats panel MUST show the active backend's name, GPU trace time (average over
  0.5 s, milliseconds, two decimals) and FPS, as in the first feature, for whichever backend is
  active. Numbers of inactive backends are not shown.
- **FR-016**: On a switch the rolling statistics MUST be reset so that no sample of the previous
  backend is mixed into the new backend's average.

**Scripted comparison**

- **FR-016a**: The active backend at startup MUST be selectable without the UI (command-line
  option or environment variable naming the backend id); an unknown or unsupported name MUST be
  reported and MUST fall back to the default of FR-014.
- **FR-016b**: A script under `tests/` MUST compare two frame dumps of the same size and print the
  fraction of pixels within a given per-channel tolerance and the maximum per-channel
  difference, exiting non-zero when the thresholds of FR-002 are not met.

**Out of scope for this feature**

- **FR-017**: The feature MUST NOT include: a user-facing GPU selector, the HIPRT backend,
  object editing or removal, rendering both backends at the same time or side by side, saving
  comparison results, or any change to the image definition of the first feature.

### Key Entities

- **Backend**: One rendering implementation, identified by a stable id and a display name
  ("Vulkan RT pipeline", "Vulkan ray query"). Has device requirements and, for the chosen GPU,
  a supported/unsupported state with a reason.
- **Backend list**: The fixed, ordered list of known backends shown by the selector, each with
  its support state; exactly one entry is active at a time (or none in the "not available"
  state).
- **Switch**: A transition from the active backend to another: has a target backend, an
  in-progress state visible in the UI, and an outcome (success, or failure with a reason and
  restoration of the previous backend).
- **Scene** and **Camera**: unchanged from the first feature; they survive a switch untouched.
- **Frame render time** and **FPS**: unchanged from the first feature, but attributed to the
  active backend and reset on a switch.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: For the reference cube and for a 1M-triangle model, the two backends' images agree
  on at least 99.9% of pixels within 2/255 per channel, with no pixel differing by more than
  8/255 per channel, as reported by the comparison script on frames dumped with each backend
  from the same scene and camera.
- **SC-002**: A user can switch between the two backends on a loaded 1M-triangle scene using only
  the visible UI; the switch completes within 5 seconds, after which the scene, object count and
  camera are unchanged.
- **SC-003**: Ten consecutive switches on a loaded scene complete without any error message, and
  the viewer's memory use after the tenth switch is within 10% of its use after the first.
- **SC-004**: With the camera still, the displayed trace time of each backend stays within ±10%
  of its median over ten readings, and the two readings carry the same label format and units.
- **SC-005**: On a GPU that supports only one of the backends, the other appears disabled with a
  reason, and the viewer behaves exactly as in the first feature.
- **SC-006**: Every acceptance scenario of the first feature still passes with either backend
  active.

## Assumptions

- The project constitution requires every backend to render the same reference image (surface
  normal of the first hit), to report GPU time of the ray dispatch only, and to be re-creatable
  at runtime; this feature is the first to exercise those rules with two backends.
- "Same image" means equality within floating-point tolerance (see Clarifications); exact
  bit-identity is not required because the two backends may order floating-point operations
  differently.
- Both backends run on the same, automatically chosen GPU (first capable discrete GPU, as in the
  first feature). A GPU that supports one backend but not the other is possible and handled by
  the selector's disabled state; GPU selection itself stays out of scope.
- The switch rebuilds the scene for the new backend from the CPU-side scene data (meshes and
  placements kept by the application), so no data is lost; the time this takes is the "visible
  transition" of Story 2, during which the window may stall (see Clarifications).
- The "Switching…" indication reuses the look of the loading overlay from the first feature.
- The selector lives in the Stats panel above the statistics; the exact widget (radio buttons
  or a drop-down) is left to planning.
- Naming the Vulkan ray query backend in this spec is a scope statement (it is the product option
  being delivered and the constitution lists it), not an implementation choice.
