# Feature Specification: Backend and Device Selection for Renderer and Viewport

**Feature Branch**: `003-backend-device-selection` (spec directory; no git branch created)

**Created**: 2026-11-19

**Status**: Draft

**Input**: User description: "Feature 003 (implemented before the HIPRT backend, which becomes 004): backend and device selection in the UI for both the renderer and the viewport. In the Stats panel the existing renderer backend selector stays, and under the selected backend the viewer lists every physical GPU that this backend's API reports, in a single device list: discrete GPUs that meet the backend's requirements are selectable, integrated GPUs and incapable devices are listed but disabled with the reason (project constitution Principle VI); choosing a device re-creates the renderer on that GPU with the scene objects re-added and the camera kept, like a backend switch. Separately, a viewport (presentation) section shows a viewport backend selector (only "Vulkan" today, laid out so that another presentation backend such as OpenGL can be added later) and, under it, the list of devices that can present to the window; choosing one re-creates the viewport (window surface and swapchain) on that GPU while the scene, camera and renderer stay; the renderer and the viewport may run on different GPUs since the frame always travels through the CPU. Each backend (current and future) reports its own device list in the viewer's common device description, so the device selector works unchanged for every backend. Startup options --gpu <index-or-name-substring> and --viewport-gpu <index-or-name-substring> (plus environment variables) pick the devices for scripted runs; the Stats panel always shows the device in use for the renderer and for the viewport. Out of scope: HIPRT itself, an OpenGL viewport, object editing, persisting the selection between runs."

## Clarifications

### Session 2026-11-19

- Q: What happens to the window when the viewport is re-created on another GPU? → A: The window stays open and keeps its size, position and dock layout; only its presentation surface and swapchain are rebuilt. The last rendered frame is shown again after the rebuild (the viewer re-renders one frame), so the user does not see a blank viewport.
- Q: Which device is the renderer's default when the user switches backends? → A: The device selected for the previous backend if the new backend lists a device with the same identity (same physical GPU) and it is selectable; otherwise the first selectable device of the new backend's list.
- Q: Can the viewport and the renderer be on different GPUs? → A: Yes, any combination of selectable devices; the frame always travels through the CPU, so no interoperability between the two GPUs is needed. The Stats panel shows both devices so the combination is never hidden.
- Q: Should the viewport follow the renderer when the renderer moves to another GPU? → A: No. At startup the viewport defaults to the renderer's GPU when it can present there; afterwards it stays on its device until the user changes it in the Viewport section. A renderer device switch never triggers a viewport rebuild.
- Q: How are devices addressed on the command line? → A: By a case-insensitive substring of the device name only; no indices in the options or in the lists. The substring must match exactly one device of the relevant list.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Choose the GPU the renderer runs on (Priority: P1)

Under the renderer backend selector in the Stats panel, the user sees every GPU the active
backend can enumerate. Discrete GPUs that meet the backend's requirements can be chosen;
integrated GPUs and GPUs lacking a requirement are shown but disabled with a short reason. Picking
another GPU re-creates the renderer there: the scene is still loaded, the camera has not moved,
and rendering continues on the new GPU. The Stats panel names the GPU in use.

**Why this priority**: The project compares ray tracing performance across backends and GPUs; an
explicit, visible device choice is the second axis of that comparison and a constitution
requirement.

**Independent Test**: On a machine with two or more GPUs visible to the backend, select another
selectable device: rendering continues with the same scene and camera, the Stats panel shows the
new GPU name, the trace time changes. On the dev machine (one discrete, one integrated, one
software device): the integrated and software devices are listed and disabled with their
reasons; the discrete one is selected.

**Acceptance Scenarios**:

1. **Given** the viewer is running, **When** the user looks at the Stats panel, **Then** under the
   active renderer backend a device list shows every GPU reported by that backend, in the
   backend's enumeration order, with the device in use selected.
2. **Given** a device is an integrated GPU, **When** it is listed, **Then** it is disabled with the
   reason "Integrated GPU"; a device missing a requirement is disabled with the missing
   requirement as the reason; a software device is disabled with "CPU / software device".
3. **Given** a scene is loaded and another selectable device exists, **When** the user selects
   it, **Then** within a short visible transition the renderer runs on that device, the object
   count and camera are unchanged, and the Stats panel names the new device.
4. **Given** the user selects the device already in use, **When** the selection is confirmed,
   **Then** nothing happens.
5. **Given** the re-creation on the chosen device fails, **When** the failure occurs, **Then** a
   message names the device and the reason, the scene and camera are kept, and the renderer is
   restored on the previous device.
6. **Given** the user switches backends, **When** the new backend becomes active, **Then** its
   device list is shown and its default device follows the Clarifications rule (same physical
   GPU if selectable, otherwise the first selectable device).
7. **Given** a model is loading or a switch is in progress, **When** the user looks at the
   device list, **Then** it is disabled until the operation finishes.

---

### User Story 2 - Choose the GPU the viewport presents on (Priority: P2)

A separate "Viewport" section in the Stats panel shows the presentation backend (only "Vulkan"
today, with room for others) and, under it, the GPUs that can present to the window. Picking
another GPU rebuilds the viewport's presentation on that GPU; the window, the scene, the camera
and the renderer are untouched, and the image is shown again right after the rebuild.

**Why this priority**: Separating the presentation GPU from the render GPU is what the
architecture was built for (frame through the CPU); making it selectable lets the user test the
renderer on one GPU while presenting on another, and prepares a second presentation backend.

**Independent Test**: On the dev machine, select the integrated GPU as the viewport device: the
window keeps working, the Stats panel shows "Viewport: Vulkan on <integrated GPU>", the renderer
still runs on the discrete GPU, and the rendered frames keep appearing. Select the discrete GPU
again: the same.

**Acceptance Scenarios**:

1. **Given** the viewer is running, **When** the user looks at the Stats panel, **Then** a
   "Viewport" section shows the presentation backend selector with "Vulkan" selected and a list
   of the devices that can present to the window, with the device in use selected.
2. **Given** a device cannot present to the window (no presentation support, or missing
   presentation requirements), **When** it is listed, **Then** it is disabled with the reason.
3. **Given** a scene is displayed, **When** the user selects another presentable device, **Then**
   the window stays open with the same size and layout, presentation moves to that device, the
   image is visible again after the rebuild, and the renderer, scene and camera are unchanged.
4. **Given** the viewport rebuild fails, **When** the failure occurs, **Then** a message names the
   device and the reason and presentation is restored on the previous device; if that fails too,
   the viewer exits with the error logged (no window can be shown).
5. **Given** the presentation backend selector, **When** there is only one backend, **Then** it is
   shown selected and cannot be changed, and the section layout leaves room for more entries.
6. **Given** the renderer and the viewport are on different GPUs, **When** frames are rendered,
   **Then** the image is correct and the Stats panel shows both devices.

---

### User Story 3 - Pick devices for scripted runs (Priority: P3)

For scripted comparisons the devices can be chosen at startup without the UI: `--gpu` for the
renderer and `--viewport-gpu` for the viewport, by a case-insensitive substring of the device
name (and matching environment variables). The Stats panel and the log show which
devices were chosen.

**Why this priority**: The frame-comparison and timing scripts from feature 002 must be able to
run on a chosen GPU.

**Independent Test**: `--gpu 6800` picks the RX 6800M; `--gpu Renoir` on the dev machine (the
integrated GPU) is rejected with a message and the default device is used; `--gpu Radeon`
matches several devices and is rejected; `--viewport-gpu "Radeon Graphics"` presents on the
integrated GPU while rendering on the discrete one.

**Acceptance Scenarios**:

1. **Given** `--gpu <substring>` matches exactly one selectable device of the startup backend,
   **When** the viewer starts, **Then** the renderer runs on that device.
2. **Given** `--gpu` names a device that is not selectable (integrated, incapable) or matches
   nothing or several devices, **When** the viewer starts, **Then** a message explains why and the
   default device is used.
3. **Given** `--viewport-gpu` names a presentable device, **When** the viewer starts, **Then** the
   viewport presents on it; an unusable value is reported and the default is used.
4. **Given** the environment variables for the same settings are set, **When** no option is
   given, **Then** they apply with the same rules (options take precedence).

---

### Edge Cases

- **Only one selectable device** (dev machine for the renderer): the list still shows all
  devices with the disabled ones explained; no switch is possible.
- **Device list differs between backends**: each backend reports its own list; a device present
  for one backend may be missing or disabled for another.
- **Renderer device switch while the viewport is on that same GPU**: the viewport stays where it
  is; the two are independent after startup.
- **Viewport rebuild while loading a model**: the viewport section is disabled during a load and
  during a renderer switch; a viewport rebuild in turn disables the renderer selectors until it
  finishes.
- **Window resized during a viewport rebuild**: the new size is applied on the first frame after
  the rebuild.
- **Device disappears (external GPU unplugged)**: outside the scope; the viewer reports the
  failure as a failed switch.
- **Startup with no selectable device for any backend**: unchanged from feature 002 ("rendering
  not available"), the device list shows every device disabled with its reason.

## Requirements *(mandatory)*

### Functional Requirements

**Device lists**

- **FR-001**: Every renderer backend MUST report the list of physical devices visible through its
  API in the viewer's common device description (name, type, capabilities), in a stable order,
  so that one device selector serves every backend.
- **FR-002**: The device list of the active renderer backend MUST be shown under the backend
  selector in the Stats panel, every device listed; a device is selectable only when it is a
  discrete GPU meeting the backend's requirements; integrated GPUs, software devices and
  incapable devices MUST be listed but disabled with a short reason.
- **FR-003**: The device in use MUST be marked as selected and its name MUST be shown in the
  Stats panel for the renderer and for the viewport at all times.

**Renderer device switch**

- **FR-004**: Selecting another selectable device MUST re-create the renderer on that device with
  every scene object re-added and the camera unchanged, following the same rules and indications
  as a backend switch (feature 002: overlay, blocking rebuild, statistics reset, restore on
  failure).
- **FR-005**: Selecting the device already in use MUST do nothing.
- **FR-006**: When the backend is switched, the new backend's default device MUST be the device
  with the same physical identity as the previous one if it is selectable for the new backend,
  otherwise the first selectable device of the new backend's list.
- **FR-007**: The renderer device list and backend selector MUST be disabled while a model is
  loading, while a renderer switch is in progress and while a viewport rebuild is in progress.

**Viewport backend and device**

- **FR-008**: The Stats panel MUST show a "Viewport" section with a presentation backend selector
  (currently only "Vulkan", selected and not changeable) and, under it, the list of devices that
  can present to the window; non-presentable devices MUST be listed but disabled with the
  reason.
- **FR-009**: Selecting another presentable device MUST rebuild the viewport's presentation on
  that device while keeping the window (size, position, dock layout), the scene, the camera and
  the renderer; after the rebuild the viewer MUST show a rendered frame again within one frame
  of rendering resuming.
- **FR-010**: A failed viewport rebuild MUST be reported with the device and reason and the
  previous device restored; if restoring fails as well, the viewer MUST exit with the error
  logged.
- **FR-011**: The renderer device and the viewport device MAY be any pair of selectable devices;
  the frame path through the CPU MUST remain the only link between them. At startup the viewport
  defaults to the renderer's device when it can present there (otherwise the first presentable
  device); after that the two selections are independent: a renderer backend or device switch
  MUST NOT change the viewport device.
- **FR-012**: The viewport selectors MUST be disabled while a model is loading, while a renderer
  switch is in progress and while a viewport rebuild is in progress.

**Startup options**

- **FR-013**: `--gpu <value>` and `--viewport-gpu <value>` (and the environment variables
  `RTX_VIEWER_GPU` / `RTX_VIEWER_VIEWPORT_GPU`, lower priority) MUST select the renderer and
  viewport devices at startup; `<value>` is a case-insensitive substring of the device name that
  matches exactly one device of the relevant list. No numeric indices are accepted or shown.
- **FR-014**: A value that matches no device, matches several, or names a device that is not
  selectable / not presentable MUST be reported in Messages with the reason and MUST fall back to
  the default choice.

**Out of scope**

- **FR-015**: The feature MUST NOT include: the HIPRT backend, a second presentation backend,
  object editing, persisting the selection between runs, or hot-plug handling.

### Key Entities

- **Device**: A physical GPU (or software device) as reported by a backend: name, type,
  capabilities, a stable identity usable to recognize the same physical GPU across backends.
- **Device list**: The ordered devices a backend reports, each with selectable / reason for the
  current purpose (rendering with that backend, or presenting to the window).
- **Renderer selection**: Active renderer backend + its device in use.
- **Viewport selection**: Presentation backend (Vulkan) + its device in use.
- **Switch** (feature 002): extended with a target device; a viewport rebuild is the viewport's
  counterpart with the same in-progress and failure states.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On the dev machine the renderer device list shows three entries — the discrete GPU
  selectable, the integrated GPU and the software device disabled with their reasons — and the
  viewport device list shows the presentable ones; 100% of listed reasons are one of the
  documented reason texts.
- **SC-002**: Moving the viewport to the integrated GPU and back on a loaded 1M-triangle scene
  completes within 2 seconds each way, with the rendered image visible within one frame of
  rendering resuming and no error message.
- **SC-003**: Ten alternating viewport device changes and ten renderer backend/device changes in
  a row complete without any error message, and memory use after the last change is within 10%
  of its value after the first.
- **SC-004**: With the renderer on the discrete GPU and the viewport on the integrated GPU, the
  dumped frame is identical to the frame dumped with both on the discrete GPU (0 differing
  pixels: the frame does not depend on the presentation device).
- **SC-005**: `--gpu` / `--viewport-gpu` by name substring pick the intended device in 100% of
  the quickstart cases, and every invalid value produces exactly one explanatory
  message and a working default.
- **SC-006**: All acceptance scenarios of features 001 and 002 still pass.

## Assumptions

- The dev machine exposes three devices to Vulkan: the integrated Radeon (Renoir), the discrete
  RX 6800M and the llvmpipe software device; the integrated GPU can present, so the viewport
  device switch can be exercised there; the renderer device switch can only be exercised in its
  "no other selectable device" form on this machine and is otherwise validated by unit tests.
- Device identity across backends is derived from stable hardware identifiers the APIs expose
  (such as the PCI address); when a backend cannot provide one, the name is used.
- A viewport rebuild follows the blocking policy of feature 002: an indication is drawn for one
  frame, then the window may stall until the rebuild finishes.
- The viewport device list contains the devices that can present to the window and meet the
  presentation requirements; the device policy for rendering (discrete only) does not apply to
  presentation, so an integrated GPU is a valid viewport device.
- The presentation backend selector is a single-entry control in this feature; adding an entry
  later must not change the device list contract.
- Naming Vulkan as the presentation backend is a scope statement (the constitution defines the
  viewport implementation), not an implementation choice.
