# Feature Specification: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

**Feature Branch**: `001-vulkan-rt-obj-viewer` (spec directory; no git branch was created)

**Created**: 2026-11-06

**Status**: Draft

**Input**: User description: "First feature: the user launches the application, opens an OBJ file through a dialog, and sees the model in a viewport panel, rendered by the Vulkan ray tracing pipeline backend as surface normals. The user can rotate the camera with the mouse and move with WASD. The UI shows the frame render time. Other backends, GPU selection, and object editing are out of scope." (original text in Ukrainian)

## Clarifications

### Session 2026-11-06

- Q: When the user opens a second OBJ file while a model is already shown, should it replace the current model or be added to the scene? → A: Add to scene; each opened file becomes a new object in the scene, and earlier objects stay.
- Q: Which surface normal should be shown as color at a hit point? → A: Always the flat geometric normal of the hit triangle; normals stored in the OBJ file are ignored.
- Q: While a large OBJ file is being read and prepared, what should the viewer do with the existing scene? → A: Freeze with indicator; rendering and camera input pause during loading, while the window keeps redrawing a "Loading…" overlay.
- Q: When a ray hits the back side of a triangle, which normal direction should be shown as color? → A: As stored; the normal computed from the triangle's winding is shown even when it points away from the camera, with no flipping and no back-face culling.
- Q: On which GPU should the performance targets (load time, frame rate) be checked? → A: No performance targets at this stage; instead, the UI shows the frames per second (FPS) while rendering.
- Q: In what pixel format do renderers hand frames to the viewport? → A: All renderers render into RGBA 32-bit float; the viewport also receives RGBA32F data; the presentation surface uses whatever format the display supports.
- Q: Should the frame travel as a GPU image or a GPU buffer? → A: A plain buffer on both sides: the renderer renders into an RGBA32F buffer (4 floats per pixel), and the viewport receives the frame into its own RGBA32F buffer, not an image.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Open an OBJ file and see the model (Priority: P1)

A user launches the viewer, chooses "Open" from the UI, picks a Wavefront OBJ file in a file
dialog, and the model appears in the viewport panel. Each visible pixel of the model is colored
by the direction of the surface it hits (surface normal mapped to color), so the shape is easy to
read without any lighting. The model is automatically centered and scaled to fit the view,
whatever its original size or position in the file.

**Why this priority**: This is the end-to-end path that proves the whole chain works: application
start, file selection, model loading, ray traced rendering by the Vulkan ray tracing pipeline
backend, and presentation in the viewport. Without it nothing else in this feature has anything
to show.

**Independent Test**: Launch the application, open a known OBJ file (for example a cube and a
sphere), and confirm that the model is visible in the viewport panel, centered, fully in view,
and colored by surface direction.

**Acceptance Scenarios**:

1. **Given** the application has just started, **When** the main window appears, **Then** it
   contains a viewport panel showing an empty scene (background only) and a visible way to open
   a file.
2. **Given** the application is running, **When** the user chooses to open a file, **Then** a
   file dialog appears that offers OBJ files.
3. **Given** the file dialog is open, **When** the user selects a valid OBJ file and confirms,
   **Then** the model appears in the viewport panel, centered, entirely within view, and colored
   by surface direction.
4. **Given** the file dialog is open, **When** the user cancels it, **Then** the scene and view
   are unchanged and no error is shown.
5. **Given** a model is displayed, **When** the user opens a second valid OBJ file, **Then** the
   second model is added to the scene and both models are visible together, each centered and
   scaled independently (so they overlap around the origin).
6. **Given** a model is displayed, **When** the user resizes the window or the viewport panel,
   **Then** the image fills the new panel size without stretching or distortion.
7. **Given** the user selects a file that cannot be read or is not a valid OBJ mesh, **When**
   loading fails, **Then** the UI shows an error message naming the file and the reason, and
   the previously displayed scene (if any) remains on screen.

---

### User Story 2 - Navigate around the model (Priority: P2)

With a model on screen, the user inspects it from different angles: dragging with the mouse in
the viewport orbits the camera around the model, and the W, A, S, D keys move the camera forward,
left, backward, and right relative to the current view direction.

**Why this priority**: Looking at a model from a single fixed angle has limited value; navigation
makes the viewer actually usable for inspecting a scene and for comparing renders from different
viewpoints.

**Independent Test**: With any model loaded, drag the mouse in the viewport and press each of
W, A, S, D, confirming the view changes as described and the image keeps updating smoothly.

**Acceptance Scenarios**:

1. **Given** a model is displayed, **When** the user drags with the mouse inside the viewport
   panel, **Then** the camera orbits around the model's center and the view updates
   continuously while dragging.
2. **Given** a model is displayed, **When** the user holds W or S, **Then** the camera moves
   forward or backward along its view direction for as long as the key is held.
3. **Given** a model is displayed, **When** the user holds A or D, **Then** the camera moves left
   or right perpendicular to its view direction for as long as the key is held.
4. **Given** the mouse pointer is outside the viewport panel and the panel does not have focus,
   **When** the user drags the mouse or presses W, A, S, or D, **Then** the camera does not move.
5. **Given** the user has moved the camera, **When** a new model is opened, **Then** the camera
   returns to the default viewpoint that shows the whole scene.

---

### User Story 3 - See how long each frame takes to render (Priority: P3)

While the model is displayed, the UI continuously shows how long the GPU spent rendering the
current frame, so the user can judge the backend's ray tracing performance on this scene.

**Why this priority**: Measuring render time is the purpose of the project as a whole (comparing
backends). In this first feature there is only one backend, so the value is a baseline
measurement rather than a comparison; it builds on Stories 1 and 2 but is not needed to view a
model.

**Independent Test**: Load a model and confirm that a render time value in milliseconds is
visible and updates while the camera moves; load a much heavier model and confirm the value
changes accordingly.

**Acceptance Scenarios**:

1. **Given** the viewport is rendering, **When** the user looks at the UI, **Then** a frame render
   time is shown in milliseconds, labeled so that it is clearly the render time of the active
   backend.
2. **Given** the render time is displayed, **When** frames continue to be rendered, **Then** the
   displayed value updates at least 4 times per second and shows a short-window average so that
   it remains readable.
3. **Given** a new model is being loaded, **When** the one-time scene preparation happens,
   **Then** that preparation time is not included in the displayed per-frame render time.
4. **Given** the viewport is rendering, **When** the user looks at the UI, **Then** the current
   frames per second (FPS) is shown next to the render time, as a separately labeled value.

---

### Edge Cases

- **No capable GPU**: the machine has no discrete GPU that supports the Vulkan ray tracing
  pipeline backend's requirements. The application still starts, the viewport shows a clear
  message explaining that ray traced rendering is unavailable and why, and the application does
  not crash.
- **Empty or degenerate mesh**: the OBJ file parses but contains no faces (only vertices, or
  nothing). The load is rejected with a message saying the file contains no renderable geometry;
  the previous scene stays.
- **Flat or zero-size model**: all vertices lie in a plane or at a single point. A planar model
  is still centered and scaled using its largest extent; a model with zero extent in every
  direction is rejected as having no renderable geometry.
- **Polygonal faces**: faces with more than three vertices are displayed correctly (as if split
  into triangles).
- **Multiple groups or objects in one file**: the whole file is treated as a single model.
- **Material and texture references**: references to material libraries or textures are ignored;
  a missing material file does not cause the load to fail.
- **Malformed lines**: the file contains lines that cannot be parsed or face indices that point
  outside the vertex list. The load fails with a message identifying the problem; the previous
  scene stays.
- **Large models**: while a model with millions of triangles is being prepared, the viewport
  freezes on its last image under a "Loading…" overlay; the window still responds to moving,
  resizing, and closing.
- **Camera inside the model or very far away**: the user can move with WASD into or far away from
  the model; rendering stays correct (surfaces seen from inside are still colored by normal,
  empty space shows background).
- **Viewport panel collapsed to zero size or hidden**: rendering pauses without errors and
  resumes when the panel becomes visible again with a non-zero size.

## Requirements *(mandatory)*

### Functional Requirements

**Application and layout**

- **FR-001**: The application MUST open a main window containing a dockable viewport panel that
  displays the rendered image, and UI controls outside the image for opening a file and showing
  render statistics.
- **FR-002**: On startup, the application MUST automatically choose a GPU that can run the
  Vulkan ray tracing pipeline backend, using only discrete GPUs, with no user choice involved.
  The name of the GPU in use MUST be shown in the UI.
- **FR-003**: If no suitable GPU is available, the application MUST still start and MUST show a
  message in the UI explaining why rendering is unavailable.

**Opening a model**

- **FR-004**: Users MUST be able to open a model through a native file dialog that filters for
  OBJ files (with an option to show all files).
- **FR-005**: The system MUST load Wavefront OBJ files containing vertex positions and faces with
  three or more vertices; polygons with more than three vertices MUST be rendered as their
  triangulation.
- **FR-006**: The system MUST treat all geometry in one file as a single model, and MUST ignore
  material, texture, and other non-geometry statements without failing.
- **FR-007**: After loading, the system MUST center the model at the scene origin and scale it
  uniformly so that its largest dimension fits exactly within the range -1 to 1 on every axis,
  preserving proportions, without altering the model's own geometry data.
- **FR-008**: Opening a new file MUST add its model to the scene as a new object; all previously
  loaded objects MUST remain in the scene and stay visible. Each object is centered and scaled on
  its own per FR-007, so objects overlap around the origin. There is no limit on the number of
  objects other than available memory.
- **FR-009**: If a file cannot be opened or does not contain a valid, non-empty mesh, the system
  MUST show an error message containing the file name and a human-readable reason, and MUST keep
  the previously displayed scene unchanged.
- **FR-010**: Cancelling the file dialog MUST leave the application state unchanged.
- **FR-011**: While a model is being loaded and prepared for rendering, scene rendering and
  camera input MUST pause, the "Open" action MUST be disabled, and the window MUST keep redrawing
  (at least 10 times per second) a "Loading…" overlay naming the file, so the application never
  appears hung. Rendering resumes automatically when loading finishes or fails.

**Rendering**

- **FR-012**: The viewport image MUST be produced by the Vulkan ray tracing pipeline backend by
  tracing one primary ray per pixel from the camera into the scene.
- **FR-012a**: Every renderer MUST render its frame into a plain GPU buffer (not an image) of
  RGBA32F texels: four 32-bit floats per pixel, row-major, top row first. Normal colors are
  stored as floats in [0, 1] in R, G, B, and alpha is 1.0 for every pixel. This format is part of
  the renderer contract and applies unchanged to every future backend.
- **FR-012b**: The frame MUST keep the RGBA32F format, with no conversion or quantization, along
  the whole path from renderer to viewport: the renderer's GPU output buffer, the CPU-visible
  copy, and the viewport's own GPU buffer. The viewport MUST receive the frame into an RGBA32F
  GPU buffer of the frame's size, not into an image.
- **FR-012c**: Conversion out of RGBA32F MUST happen only when the viewport draws to the
  presentation surface. The surface uses whichever format the display supports; the viewport
  picks one from the formats the surface reports and MUST NOT require any particular one.
- **FR-012d**: The color seen on screen MUST NOT depend on which surface format was chosen: a
  frame value of 0.5 MUST appear as mid-intensity (about 128 of 255) whether the surface is sRGB
  or linear, so the viewport compensates for sRGB encoding when needed.
- **FR-013**: For each pixel whose ray hits the model, the pixel color MUST represent the
  world-space geometric (flat) normal of the closest hit triangle, with each normal component
  mapped linearly from [-1, 1] to the full color range of the corresponding red, green, or blue
  channel. Vertex normals stored in the OBJ file MUST NOT be used, so every triangle shows one
  uniform color. Triangles MUST be hit from both sides (no back-face culling), and the normal MUST
  NOT be flipped toward the camera.
- **FR-014**: Pixels whose rays hit nothing MUST show a single constant background color that no
  unit-length normal can map to under FR-013, so background and model are always distinguishable.
- **FR-015**: The rendered image MUST match the current size of the viewport panel in pixels and
  MUST keep the correct aspect ratio when the panel is resized.
- **FR-016**: The viewport MUST re-render continuously so that camera movement and panel resizing
  are reflected without the user needing to trigger a refresh.

**Camera**

- **FR-017**: After a model is loaded, the camera MUST be placed at a default viewpoint that
  looks at the scene origin and shows the whole [-1, 1] cube that contains every normalized object.
- **FR-018**: Dragging with the left mouse button inside the viewport panel MUST orbit the camera
  around its target point: horizontal motion rotates around the vertical axis, vertical motion
  changes the elevation angle, and the elevation MUST be limited so the camera never flips over
  the top or bottom.
- **FR-019**: Holding W / S MUST move the camera forward / backward along its view direction, and
  holding A / D MUST move it left / right perpendicular to the view direction; movement MUST move
  the camera and its orbit target together, and its speed MUST be independent of the frame rate.
- **FR-020**: Camera input (mouse and keyboard) MUST be processed only while the viewport panel is
  hovered or has focus, so that typing or clicking in other UI elements does not move the camera.

**Render time**

- **FR-021**: The UI MUST display the GPU time spent rendering the current frame, in
  milliseconds, with at least two decimal places.
- **FR-022**: The displayed render time MUST cover only the work of tracing the rays for the frame.
  One-time scene preparation after loading, transfers of the image to the display, and UI
  drawing MUST NOT be included.
- **FR-023**: The render time MUST be measured on the GPU itself; elapsed CPU wall-clock time MUST
  NOT be used as a substitute.
- **FR-024**: The displayed value MUST be refreshed at least 4 times per second. It MUST be the
  average of the per-frame render times collected over the last 0.5 seconds, and the UI label MUST
  state that it is an average.
- **FR-024a**: The UI MUST also display the current frames per second (FPS) of the viewer while
  it is rendering, refreshed at least 4 times per second. FPS is a separate, clearly labeled
  value that describes the whole application frame; it MUST NOT replace or be mixed with the GPU
  render time of FR-021–FR-023.

**Out of scope for this feature**

- **FR-025**: The feature MUST NOT include: rendering backends other than the Vulkan ray tracing
  pipeline backend, a user-facing GPU selector, removing objects, moving/rotating/scaling objects
  (gizmo or numeric input), clearing the scene, saving or loading scenes,
  materials, lighting, or mesh formats other than OBJ.

### Key Entities

- **Scene**: The ordered list of all objects loaded during the session. Starts empty; grows by
  one object per successfully opened file; never shrinks in this feature.
- **Model (scene object)**: One mesh loaded from one OBJ file. Has its triangle geometry
  (vertex positions and triangles; file normals are not used), the source file name, its
  axis-aligned bounding box, and
  a placement transform that centers and scales it into the [-1, 1] cube.
- **Camera**: The user's viewpoint. Has a target point it orbits around, an orbit distance,
  horizontal and vertical orbit angles, and a fixed field of view. Changed by mouse drag and WASD.
- **Frame buffer**: The renderer's output for one frame, a flat buffer of width × height pixels, four 32-bit float
  channels (RGBA32F). It is the only data a renderer hands to the viewport.
- **FPS**: The number of application frames presented per second, shown next to the render
  time; describes overall viewer responsiveness, not backend performance.
- **Frame render time**: The measured GPU time for tracing one frame, in milliseconds, belonging
  to the active backend; shown in the UI.
- **GPU in use**: The automatically chosen graphics device, described by its name and whether it
  supports the backend's requirements; shown in the UI.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A first-time user can go from launching the application to seeing a chosen OBJ
  model on screen in under 30 seconds, using only the visible UI and no documentation.
- **SC-002**: A model of 1 million triangles can be opened and displayed without errors; load time
  is observed but has no pass/fail threshold in this feature.
- **SC-003**: While rendering, both the FPS value and the average GPU render time are visible and
  update while the user orbits and moves; no minimum frame rate is required in this feature.
- **SC-004**: For 100% of a test set of OBJ files of very different sizes and positions (from
  sub-millimeter to kilometer-scale coordinates, placed far from the origin), the model appears
  centered and entirely within the default view after loading.
- **SC-005**: For 100% of a test set of invalid inputs (missing file, empty file, non-OBJ file,
  out-of-range face indices), the application shows an error message and keeps running with the
  previous scene intact.
- **SC-006**: Rendering a simple reference scene (an axis-aligned cube viewed head-on) produces
  face colors that a viewer can match to the expected normal directions (for example, the face
  pointing toward +X is predominantly red).
- **SC-007**: Rendering the same model from the same viewpoint ten times in a row yields
  displayed render times that differ from their median by no more than 10%, showing the
  measurement is stable enough to compare against future backends.
- **SC-008**: On a machine without a capable GPU, the application starts and shows an
  explanatory message within 5 seconds, with no crash.

## Assumptions

- The target user is a developer or graphics enthusiast on Linux with a discrete GPU that
  supports hardware ray tracing; this matches the project's purpose of benchmarking ray tracing
  backends.
- Since GPU selection is out of scope, the device is chosen automatically: the first discrete GPU
  that meets the backend's requirements. Integrated GPUs are not used. A manual selector arrives
  in a later feature.
- Opening a new file adds to the scene (see Clarifications). Because object editing and removal
  are out of scope here, overlapping objects cannot be separated or removed until the
  object-editing feature; restarting the application is the way to get an empty scene.
- The displayed normal is always the flat normal of the hit triangle (see Clarifications),
  computed from the triangle's vertex positions in winding order and transformed to world space
  using the object's placement transform.
- Because normals are not flipped (see Clarifications), back faces and the inside of open meshes
  show the color of their stored normal direction, which makes inverted winding visible.
- The background color is a constant dark neutral gray.
- The camera uses a perspective projection with a fixed vertical field of view (around 45°); there
  is no zoom control in this feature beyond moving forward and backward with W and S.
- Orbit uses left-mouse drag; movement speed is a fixed number of scene units per second chosen so
  that crossing the normalized model takes about one to two seconds.
- The render time label includes the backend name, so the same panel can later show other
  backends without ambiguity.
- The RGBA32F frame format (FR-012a–FR-012d) is a technical constraint set explicitly by the user
  so that every backend hands over identical, unquantized data; it is deliberately fixed in the
  spec rather than left to planning.
- Naming the Vulkan ray tracing pipeline backend in this spec is a scope statement required by the
  user and the constitution (it is the product option being delivered), not an implementation
  choice left open for planning.
- Frames are not rendered while loading, so no render time is measured or displayed for that
  period; the display shows the last value until rendering resumes.
- Scene persistence, lighting, materials, and textures are out of scope per the project
  constitution.
