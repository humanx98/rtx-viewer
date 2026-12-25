# rtx-viewer Constitution

rtx-viewer is a C++23 desktop viewer for Linux and Windows whose primary purpose is to compare the
ray tracing performance of several GPU backends on identical scenes. The viewer loads meshes
from the filesystem, lets the user navigate the scene with mouse and keyboard, edit or remove
objects, switch the rendering backend and GPU device at runtime, and shows the measured render
time for each backend. Every rule below exists to keep that comparison fair, repeatable, and
easy to extend with new backends.

## Core Principles

### I. Modern C++ Toolchain

- All project code MUST be C++23. The build MUST use CMake 3.28 or newer with the Ninja
  generator. Linux builds MUST compile with GCC 14+ or Clang 18+; Windows builds MUST compile
  with MSVC 19.50+ (Visual Studio 2026) for x64.
- Warnings MUST be treated as errors on all project targets with every supported compiler, each
  at a comparably strict level. Third-party code under
  `third_party/` is exempt and MUST be compiled with warnings suppressed rather than lowering
  the project-wide warning level.
- Code MUST be formatted with clang-format and MUST pass clang-tidy with the repository
  configuration before merge.
- Recoverable failures (file not found, unparsable mesh, device lacks required extensions,
  backend unavailable) MUST be reported through `std::expected<T, Error>` and surfaced to the
  user in the UI. Exceptions or process termination are reserved for unrecoverable states
  (out of memory, lost device, internal invariant violated) and MUST log the cause before
  exiting.

Rationale: a short list of modern compilers keeps the codebase small and consistent, and explicit
error values keep "backend not available on this machine" a normal, visible condition rather
than a crash.

### II. Backend Isolation

- All rendering MUST go through a single abstract `Renderer` interface. Concrete
  implementations are: Vulkan ray tracing pipeline (`VK_KHR_ray_tracing_pipeline`), Vulkan ray
  query (`VK_KHR_ray_query`), and HIPRT. Additional backends MUST be added as new
  implementations of the same interface, never as special cases elsewhere.
- Backend-specific types (`Vk*`, `hip*`, `hiprt*`, driver handles, SPIR-V or kernel blobs)
  MUST NOT appear in any header outside that backend's own implementation directory. Scene,
  camera, UI, and Viewport code MUST depend only on the `Renderer` interface and on plain
  project types (glm, `std::span`, project structs).
- A backend MUST be constructible for a user-selected physical device and MUST be
  destroyable and re-creatable at runtime when the user switches backend or device without
  restarting the application.
- Every backend MUST produce the same image for the same scene and camera within the
  tolerance of floating-point differences. The reference output is the per-pixel surface
  normal of the first hit (see Section "Technology Stack & Platform Constraints").

Rationale: the project's value is a like-for-like comparison. Any leakage of one backend's
types or behaviour into shared code biases the comparison and makes the next backend harder
to add.

### III. Renderer / Viewport Decoupling

- The on-screen `Viewport` is a separate abstract interface with exactly one implementation:
  Vulkan, presenting through GLFW and Dear ImGui (docking branch).
- A `Renderer` and the `Viewport` share no GPU resources except, on the optional GPU frame
  path, exactly two: the RGBA32F frame memory and the semaphores that order the renderer's
  write before the viewport's read. The mandatory CPU frame contract is: Renderer renders into
  its own plain GPU buffer → Renderer copies that buffer to CPU-visible memory → caller waits
  for the copy to complete → the CPU data is uploaded into the Viewport's own GPU buffer.
  Images MUST NOT be used to carry the frame on either side. Both contracts MUST be
  implemented identically for every backend.
- The frame format is fixed: every `Renderer` MUST render its frame as a flat array of RGBA32F
  texels (four 32-bit floats per pixel, row-major, top row first), with color in R, G, B and
  alpha set to 1.0. The frame MUST stay RGBA32F, with no conversion or quantization, at every
  step of the frame contract: the Renderer's GPU buffer, the CPU-visible copy, and the
  Viewport's GPU buffer.
- Conversion out of RGBA32F MUST happen only when the Viewport draws to the presentation
  surface. The surface format is whichever the display supports; the Viewport MUST pick from
  the formats the surface reports and MUST NOT require a specific one. On-screen color MUST NOT
  depend on the chosen surface format: the Viewport MUST compensate for sRGB encoding so that a
  frame value of 0.5 is displayed as mid-intensity on both sRGB and linear surfaces.
- Exactly one `VkInstance` MUST exist per process for the project's own code. The Viewport and
  each Vulkan-based Renderer MUST create their own logical `VkDevice`; they MAY target different
  physical devices. The only exception is the speech-to-text library (Principle IX), which owns a
  second, private `VkInstance`: its symbols MUST stay inside its own shared libraries, it MUST share
  no Vulkan object with the project, and it MUST NOT create the instance before the user first uses
  voice input.
- The GPU frame path (the frame handed over on the same physical GPU through shared memory
  and semaphores) is optional: it MUST be selectable by the user, MUST keep the CPU path as the
  fallback whenever it is unavailable or fails, MUST be verified by a run-time self-check
  before use, and MUST NOT be included in the measured render time (Principle IV). Memory
  imported from the other side MAY be bound directly (the allocator cannot import it).
- The GPU frame path MUST use the native handle type of the platform: POSIX file descriptors on
  Linux, Win32 handles on Windows. Shared interfaces MUST carry these handles in a plain project
  type without operating system headers, and exactly one owner MUST release each handle. A level
  of the path that a platform, driver or runtime does not support MUST be reported as unavailable
  with the reason, like any other failed self-check.

Rationale: the CPU round-trip is slower but makes every backend presentable through the same
path, including HIPRT, which has no native Vulkan presentation. Keeping the two sides
independent is what allows changing backend or device without rebuilding the window. A single
unquantized float frame format means every backend hands over bit-comparable data, and display
format differences between machines cannot change what the user sees.

### IV. Measurable Performance

- Every `Renderer` implementation MUST report the GPU time spent rendering one frame, measured
  with that API's GPU timestamp queries (Vulkan timestamp query pool; HIP events for HIPRT).
  CPU wall-clock time is NOT an acceptable substitute for this value.
- The reported time MUST cover only the ray tracing dispatch for the frame. Acceleration
  structure builds, buffer uploads, the GPU→CPU readback, and the Viewport upload MUST be
  excluded from the per-frame render time and MAY be reported separately.
- The UI MUST display the current backend's per-frame render time, and MUST show the same
  metric in the same units for every backend.
- A change that alters the measurement scope or units for one backend MUST be applied to all
  backends in the same change.

Rationale: a benchmark whose backends measure different things is worthless. This principle
makes the measurement itself part of the backend contract.

### V. Normalized Scene Model

- The scene is an in-memory list of meshes and a list of instances. An instance refers to one mesh and
  has its own matrix (`glm::mat4`); a mesh can have any number of instances, also none. Supported
  operations are: load a mesh from a file, add an instance, remove either, remove everything, rename, hide and
  show an instance, edit the matrix of an instance (as position, rotation and scale, or as a whole), and undo.
- The geometry of a mesh MUST exist once in main memory and once per active renderer, whatever the number
  of its instances. On every backend an instance MUST cost only its entry in the top-level structure.
- Scene operations MUST be a layer of its own with structured arguments and structured results,
  independent of who asks for them. The user reaches them by writing or talking to the Assistant
  (Principle IX), and opening, clearing, undo, the fixed views and snapshots also with buttons. The UI MUST NOT have an
  object list panel, a gizmo or numeric edit fields.
- Every change of the scene MUST go through that layer, so that undo and the active renderer never
  disagree with the scene. An edit of the instance matrix, hiding and showing MUST NOT rebuild geometry on any
  backend.
- The camera and the settings of the viewer (pause, VSync, backend, GPUs, frame path) MUST be readable and
  changeable through the same layer. Mouse, keyboard and the Controls of the UI stay; both ways MUST
  show the same state. There MUST be one history for undo: it takes back the last thing the user changed, whether
  scene, camera or setting. A setting that is unavailable MUST be reported with the reason.
- On load, the mesh's axis-aligned bounding box MUST be computed on the CPU and the initial
  instance matrix MUST be set so that the object is centered at the origin and its largest
  extent fits within [-1.0, 1.0] on x, y, and z, preserving aspect ratio. Mesh vertex data
  MUST NOT be modified to achieve this; only the instance matrix is.
- Mesh loading MUST go through a `MeshLoader` interface. The first and only required format is
  Wavefront OBJ. Additional formats are new `MeshLoader` implementations.
- Scene persistence (save/load of a scene file) is out of scope and MUST NOT be implemented
  without a constitution amendment.
- The rendered output is the world-space surface normal of the closest hit, mapped to RGB.
  There are no materials, no light sources, and no shading model. The camera is an orbit
  camera driven by the mouse, WASD translation and the camera operations; it has no physical parameters
  and a fixed field of view.

Rationale: a fixed, minimal scene model keeps all backends trivially comparable and keeps
"load an arbitrary OBJ and look at it" working without per-object fiddling.

### VI. Device Policy

- The UI MUST list every physical GPU reported by the active backend's API, in a single device
  selector.
- Integrated GPUs MUST appear in the list but MUST NOT be selectable. Discrete GPUs that lack
  the extensions or features a backend requires MUST also be listed and disabled, with the
  reason shown.
- Device enumeration and filtering MUST be pure CPU logic over a plain description struct
  (name, vendor, type, capability flags) so it can be unit tested without a GPU.

Rationale: the benchmark targets discrete GPUs; showing integrated and incapable devices as
disabled explains to the user why they cannot be chosen instead of silently hiding them.

### VII. Dependency Discipline

- Third-party source dependencies MUST be git submodules under `third_party/`. No package
  manager (vcpkg, Conan, FetchContent downloads) is used for them.
- Approved submodules: glm, Dear ImGui (docking branch), ImGuizmo, GLFW,
  VulkanMemoryAllocator, HIPRT, rapidobj, nativefiledialog-extended, Catch2, whisper.cpp
  (speech-to-text, with its bundled ggml), miniaudio (microphone capture). spdlog is approved as
  optional; `std::print` is the baseline logging facility.
- The UI font MUST contain the Ukrainian alphabet and MUST have a licence that allows
  redistribution. Approved: Roboto Medium (Apache License 2.0) from the Dear ImGui submodule.
- Files too large for the repository (speech models, language models) MUST NOT be committed. The
  application MAY download them, only after the user asks for it in the UI, over HTTPS from a pinned
  revision, and MUST check the result. The download uses the `curl` command-line tool of the system:
  part of Windows, an optional run-time tool on Linux. Everything except the download MUST work offline.
- The language model runs in `llama-server` of llama.cpp (MIT licence), a separate program that is not
  linked and not built here. It is delivered like the models: the official release archive of one pinned
  build for the platform, downloaded on request, checked by its SHA-256 before it is unpacked with the
  `tar` tool of the system, and kept outside git. No other downloaded program may be started.
- Claude Code is an optional run-time tool that the user installs; nothing of it is part of this project
  (Principle X).
- System-level dependencies on every platform are: a Vulkan SDK or system Vulkan loader with
  headers, `glslc` (or `glslangValidator`) and the SPIR-V headers with their CMake package (needed
  by whisper.cpp, part of the Vulkan SDK), and HIP for the HIPRT backend (ROCm on Linux, the HIP SDK
  or an equivalent HIP distribution on Windows).
- The approved submodules also need platform packages. Linux: GTK3 (nativefiledialog-extended)
  and the X11, Wayland and xkbcommon headers (GLFW). Windows: the Windows SDK that is installed
  with the MSVC toolchain, and nothing else.
- CMake MUST detect the dependencies of the platform it configures for, MUST NOT ask for those of
  the other platform, and MUST fail configuration with a clear, actionable message for that
  platform when a required one is missing.
- Shaders MUST be compiled from GLSL to SPIR-V at build time through CMake custom commands.
  Runtime shader compilation is not permitted for Vulkan backends.
- The HIPRT backend MUST be gated behind a CMake option (default ON) so the project configures
  and builds on machines without HIP with that backend absent from the UI's backend list.
- Adding a new submodule or system dependency requires a constitution amendment listing it.

Rationale: submodules make the exact dependency revision part of the repository, and
hard-failing configuration beats discovering a missing SDK at link time.

### VIII. CPU-Logic Unit Testing

- All CPU-side logic MUST have Catch2 unit tests, at minimum: bounding-box computation and
  normalization matrix, OBJ parsing through the `MeshLoader` interface, scene add/remove/edit
  operations, camera and settings operations, undo across all of them, text commands, model lookup, names of
  written files, device list filtering, and the assistant logic
  (draft and history, vocabulary, model lists, recording rules, what the language model is told and how
  its answer becomes operations), the MCP server (protocol, access checks, tools) and what is said to and
  read from Claude Code.
- Unit tests MUST run without a GPU, a display, a microphone, a speech or language model, Claude Code or a network, and
  without HIP or Vulkan runtime libraries present, on every supported platform. Tests MUST be runnable via `ctest` from the
  build directory.
- GPU rendering paths are verified manually in this phase. Automated GPU or image-comparison
  tests are out of scope and MAY be added later without an amendment, provided the unit test
  rule above still holds.

Rationale: the parts that can be tested cheaply are tested always; the parts that need
hardware are kept thin and behind interfaces so that the testable surface stays large.

### IX. Assistant and Local Speech

- The Assistant (the Chat of the UI) is the place where the user talks or writes to the viewer, and the only place
  where objects are edited. Everything else, opening a model file, moving the camera and changing the settings
  included, MUST work without it.
  Voice input MUST stay optional: writing works without a microphone and without a speech model.
- Text commands (messages that start with `/`) MUST work without any AI model. A command is only a
  way to write an operation: logic that another caller would need too belongs to the operation.
- Ordinary sentences go to the one that is selected in the panel: Claude, which is selected at the start, under
  the rules of Principle X, or a language model on the user's machine; their text then MUST NOT leave it. The viewer
  MUST NOT change the selection by itself, also when Claude cannot answer. The local model only proposes: its answer is data that is checked like a command of the
  user, and it reaches the scene only through the scene operations. The chat MUST show what was
  understood as text commands, and everything one message did MUST be one step of undo.
- The process of the language model MUST be started by the viewer without a window, only when a message
  needs it, MUST listen on the loopback address only and require a key that is new at every start, MUST
  end after a time without use, and MUST NOT outlive the viewer, however the viewer ends. The operating
  system has to guarantee the last point (a job object on Windows, a parent-death signal on Linux).
- Speech MUST be recognised on the user's machine. Recorded audio MUST NOT leave the process and
  MUST NOT be written to disk. The microphone MUST record only while the user holds the record
  button.
- Recognised text MUST NOT be sent or acted upon before the user confirms it, unless the user has switched on
  that speech is sent at once. That switch MUST be off at every start, and MUST apply only to a recording that
  ended because the user released the button.
- Loading a model, recognising speech, asking the language model, opening the microphone and downloading
  MUST NOT block the UI thread. No speech resource (video memory, second `VkInstance`, microphone) is taken before the
  user first uses voice input.
- Types of the speech and audio libraries MUST NOT appear outside their implementation directories;
  shared code depends on plain project interfaces, as in Principle II.
- Speech and the language model may use any GPU, integrated ones included, or the CPU; Principle VI
  covers renderers only. On the renderer's GPU they change measured times while they run, so the UI MUST
  show when they are active.

Rationale: the assistant is the future way to control the scene. It must not cost anything to a user
who only compares backends, and a private microphone recording must stay private.

### X. Claude and the MCP Server

- The viewer MAY offer its scene operations to other programs through a server for the Model Context
  Protocol (MCP). Its tools MUST be the operations on scene, camera and settings and a picture of the viewport, and
  nothing else: no commands of the system, no settings of the Assistant, and no files except two: the models
  that can be loaded by name, and new pictures of the viewport in the folder `snapshots/`.
- An operation that writes a file MUST NOT be able to write outside its folder, whatever name it is given, and
  MUST NOT overwrite a file. This holds for every caller.
- The server MUST be off until the user switches it on or sends a message to Claude. Other sessions MUST be able to
  change something only when the user has allowed that too, not just reading. It MUST listen on the loopback
  address only, MUST require a random key, and MUST refuse requests from web pages (`Origin`) and for
  another `Host`. Keys MUST NOT be written to a file under version control or to the log.
- Claude MAY answer the Assistant while it is selected. The panel MUST then say that messages, scene data and pictures
  leave the computer. Before the user sends a message, nothing may be sent and Claude Code MUST NOT be started. Everything else MUST keep working without Claude, without
  Claude Code and without a network.
- Claude MUST be reached only by running the Claude Code that the user has installed and signed in to,
  unmodified. The viewer MUST NOT install it, perform or imitate its sign-in, read or store its credentials,
  or ask for an API key. It MUST NOT cause costs beyond the subscription: variables and settings that
  select another way of payment MUST NOT reach the process, and a login that is not a subscription, or
  paid usage beyond its limit, MUST end the request with an explanation.
- Claude started by the viewer MUST have the tools of the viewer and no others. The viewer MUST check the
  list of tools that the process reports and end it when there is another one. Modes that skip permission
  checks MUST NOT be used.
- For the process, the rules of Principle IX for the process of the language model apply: no window, only
  while a message is worked on, and never longer than the viewer.
- Everything one message to Claude changed MUST be one step of undo, and the chat MUST show the changes as
  text commands, as with the local model; of a long list the number and the first ones are enough. When the
  answer is complete, they MAY be folded under the number of changes, one click away.
- Several operations MAY be given in one call. They MUST be the same operations as the single tools, take effect
  together between two frames, and leave nothing behind when one of them fails.

Rationale: a small local model understands single commands; requests with context need a stronger one. The
owner pays for Claude already, so it must not cost anything more, and a model that reads untrusted names and
pictures must not be able to do anything but use the viewer.

## Technology Stack & Platform Constraints

- Platforms: Linux and Windows (x64) are both first-class. A feature MUST be specified, planned
  and implemented for both; a capability that one platform cannot offer MUST be stated in the
  specification and be visible to the user as unavailable, never silently missing. macOS is out
  of scope; code MUST NOT include speculative platform branches for it.
- Platform-specific code MUST be limited to what the platforms really do differently. It MUST be
  kept in small, dedicated places (a source file or CMake module per concern) behind a common
  interface, and operating system headers MUST NOT be included from shared headers.
- Window and input: GLFW. UI: Dear ImGui docking branch with `imgui_impl_glfw` and
  `imgui_impl_vulkan`. The picture fills the window and the UI floats over it; input over the
  UI MUST NOT move the camera. Appearance MUST be separate from logic, so that the UI library can be replaced.
- Math: glm, compiled with `GLM_FORCE_RADIANS` and `GLM_FORCE_DEPTH_ZERO_TO_ONE`.
- Vulkan: Vulkan-Hpp headers from the SDK, VulkanMemoryAllocator for all device memory
  (memory imported from the other side of the GPU frame path is bound directly).
  Required extensions for the ray tracing pipeline backend: `VK_KHR_acceleration_structure`,
  `VK_KHR_ray_tracing_pipeline`, `VK_KHR_buffer_device_address`,
  `VK_KHR_deferred_host_operations`. The ray query backend requires `VK_KHR_ray_query` in
  place of `VK_KHR_ray_tracing_pipeline`.
- HIPRT: consumed as a submodule, using its bundled Orochi loader; requires HIP (ROCm on
  Linux, a HIP SDK on Windows) present on the system at configure time.
- File dialogs: nativefiledialog-extended.
- Repository layout: `src/` for project code organized by module (`core` for the shared
  `Error` type and logging, `scene`, `render`, `render/vulkan_common` for the single
  `VkInstance`, device query and helpers shared by Vulkan implementations only,
  `render/vulkan_rt`, `render/vulkan_rq`, `render/hiprt`, `viewport`, `operations` for the scene
  operations, `speech` for the speech and
  microphone interfaces, `speech/whisper`, `speech/miniaudio`, `language` for the language model
  interface, `language/llama_server` for its process, `mcp` for the MCP server and its tools, `claude`
  for the process of Claude Code, `assistant`, `ui`, `app`),
  `shaders/` for GLSL, `prompts/` for the instructions of the language model and of Claude, `config/` for files the
  user edits, `models/` for downloaded models and `llama-server` (not in git), `tools/` for developer
  scripts, `assets/` for the user's own meshes (not in git), `snapshots/` for saved pictures (not in git), `tests/` for Catch2 tests, `third_party/` for submodules. Only the
  public headers of `render/vulkan_common` (opaque instance handle) may be included from
  shared code; its internal header is for Vulkan implementation directories.

## Development Workflow & Quality Gates

- Every feature follows the Spec Kit flow: specification → plan → tasks → implementation.
  Plans MUST include a "Constitution Check" that cites each principle the feature touches.
- A change is mergeable only when: it configures and builds with warnings as errors, passes
  clang-format and clang-tidy, and all unit tests pass under `ctest`.
- A change MUST keep both platforms working. Its validation record MUST name the platforms it was
  built and run on; when one of them could not be tested, the record MUST say so and list what
  remains to be verified there.
- Changes that touch a backend MUST state in their description how the same behaviour is
  preserved (or intentionally changed) across all backends, with reference to Principles II
  and IV.
- Any deviation from a principle (for example, a temporary backend-specific hook in shared
  code) MUST be recorded in the plan's Complexity Tracking table with a justification and a
  removal plan; undocumented deviations are grounds for rejecting the change.

## Governance

- This constitution supersedes all other project practices, README notes, and ad-hoc
  conventions. Where a template or tool conflicts with it, the constitution wins.
- Amendments are made by editing this file through the `/speckit-constitution` command,
  bumping the version, and updating the Last Amended date. The change MUST include a short
  rationale and, for MAJOR bumps, a migration note for existing code.
- Versioning follows semantic versioning: MAJOR for removing or redefining a principle in a
  backward-incompatible way, MINOR for adding a principle or materially expanding guidance,
  PATCH for clarifications and wording.
- Every plan and code review MUST check compliance with the Core Principles. Complexity that
  violates a principle MUST be justified in writing or removed.

**Version**: 2.8.0 | **Ratified**: 2026-11-06 | **Last Amended**: 2026-12-25

Amendment 2.8.0 (2026-12-25): the picture fills the window instead of a dockable panel; Principles V and IX allow
buttons for opening, clearing, undo, fixed views and snapshots besides the Assistant; Principle X allows the commands of a
finished answer to be folded. Rationale: the owner wants a clearer UI in which the chat and ordinary clicking are two modes
of one panel. Existing code outside `src/ui` and `src/app` needs no migration.

Amendment 2.7.0 (2026-12-25): Principle IX selects Claude at the start instead of the local model; Principle X says that
nothing is sent before the first message, separates reading from changing for other sessions, and allows lists of
operations that take effect together or not at all. Rationale: the owner uses Claude for nearly everything, and
a request for 100 pairs of objects took about 400 calls. Existing code needs no migration.

Amendment 2.6.0 (2026-12-23): Principle V brings the camera and the settings into the operations and demands one
history for undo; Principle IX allows sending speech at once when the user switches it on; Principle X
allows Claude the camera, the settings and new pictures in `snapshots/`. Rationale: the owner wants to control the
whole viewer by talking to it, and a wrong step must be easy to take back whatever it changed. Existing code
needs no migration.

Amendment 2.5.0 (2026-12-23): adds Principle X for the MCP server and for Claude as an alternative to the
local model; Principles VII, VIII and IX and the repository layout refer to it. Rationale: the owner wants to
ask for things that need context, such as "raise it a little more", and to control the viewer from an
ordinary Claude Code session. The default stays local. Existing code needs no migration.

Amendment 2.4.0 (2026-12-23): Principle IX allows a local language model that turns sentences into scene
operations and sets the rules for its process; Principle VII describes how `llama-server` and the model
files are delivered; Principle VIII and the repository layout name the new parts. Rationale: the owner
wants to control the scene in ordinary sentences, with everything on the user's machine. A separate process
can give back all of its memory, and a failure in it cannot end the viewer. Existing code needs no migration.

Amendment 2.3.0 (2026-12-23): Principle V separates meshes from their instances and demands real instancing
on every backend; "duplicate" is replaced by "add an instance". Rationale: a copy of an object uploaded its
geometry again and built its bottom-level structure again. Migration: `Renderer::addObject` and
`removeObject` are replaced by functions for meshes and instances; done with feature 010.

Amendment 2.2.0 (2026-12-23): Principle V replaces the gizmo and the numeric input by scene
operations that are asked for in the Assistant, and names duplicate, rename and undo; Principle IX
makes the Assistant the place where the scene is edited and defines text commands; Principle VIII and
the repository layout name the new parts. Rationale: the owner wants to control the scene by writing
or talking instead of using a conventional UI. The gizmo and the numeric fields were never built, so
existing code needs no migration.

Amendment 2.1.0 (2026-12-23): adds Principle IX for the Assistant panel and local speech recognition;
Principle III lets the speech library own a second, private `VkInstance`; Principle VII approves
whisper.cpp, miniaudio, the UI font, the SPIR-V headers and the model download; Principle VIII and the
repository layout name the new parts. Rationale: the owner wants to control the scene by talking to an
assistant, and the first step is to judge how well speech is recognised. whisper.cpp creates its own
Vulkan instance and offers no way to pass one in. Existing code needs no migration.

Amendment 2.0.0 (2026-12-23): Linux and Windows are both first-class platforms; the Linux-only
constraint and the ban on Windows branches are removed. Principle I names a toolchain per platform,
Principle III the native handle type of the GPU frame path, Principle VII the system dependencies
per platform; the workflow requires a validation record per platform. Rationale: the project owner
decided that both systems must be supported equally; a rule that forbids one of them, or treats it
as an afterthought, contradicts that.

Migration for existing code: Linux behaviour, dependencies and commands do not change. Code and
CMake modules that assume Linux (POSIX file descriptors, `/proc`, `.so` names, GCC-style flags,
pkg-config checks) are to be moved behind the platform rules above by feature 006. Until that
feature is complete, the missing Windows support is a known, tracked deviation. The specifications
of features 001-005 remain as the historical record and are not rewritten.

Amendment 1.3.0 (2026-11-20): Principle III names the two resources the optional GPU frame path
shares (frame memory, handover semaphores) and its obligations (optional, CPU fallback, run-time
self-check, outside the measured time); imported external memory may bypass the allocator.
