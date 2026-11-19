# Feature Specification: HIPRT Backend

**Feature Branch**: `004-hiprt-backend` (spec directory; no git branch created; implemented after
feature 003, backend and device selection)

**Created**: 2026-11-19

**Status**: Draft

**Input**: User description: "Third feature: a HIPRT backend as a third implementation of the Renderer interface, rendering the same world-space normals image as the two Vulkan backends for the same scene and camera, and taking part in the existing backend selector and runtime switching. HIPRT (version 3.2.0, consumed as a git submodule with its bundled Orochi loader) runs on AMD GPUs through HIP/ROCm; its trace kernels are compiled at first use (which can take tens of seconds on the first run) and cached on disk for later runs, so the viewer must show that kernel compilation is in progress and reuse the cache afterwards. The backend measures its per-frame ray dispatch with HIP events, in the same units and scope as the Vulkan backends, and hands its RGBA32F frame through the same CPU path to the viewport. The HIPRT backend must run on the same physical GPU the viewer chose for Vulkan (matched by PCI bus id); if no HIP device matches, or ROCm/HIP is not installed, the backend is listed as unsupported with the reason. The project must still configure, build and run on machines without ROCm (HIPRT backend absent from the list, behind a CMake option that defaults to on). The scripted frame comparison must cover HIPRT vs the Vulkan backends. Out of scope: GPU selection by the user, object editing, NVIDIA/CUDA support, bitcode-precompiled HIPRT kernels."

## Clarifications

### Session 2026-11-19

- Q: Where is the compiled-kernel cache stored? → A: Next to the executable, in a `hiprt_cache` directory inside the build output folder, keyed by the GPU; it is build-local (ignored by git) and removed with the build directory.
- Q: What happens while kernels compile on the first run? → A: The viewer treats it like a switch: a "Compiling HIPRT kernels…" indication is shown for one frame and the window may then stall until compilation finishes (same policy as backend switching in feature 002). Startup with HIPRT preferred behaves the same way.
- Q: Which backend is active at startup when HIPRT is available? → A: Unchanged: list order is RT pipeline, ray query, HIPRT, so HIPRT is used at startup only when preferred (`--backend hiprt`) or when the Vulkan backends are unsupported.
- Q: Which acceleration-structure build quality should HIPRT use for a fair trace-time comparison? → A: The highest-quality (fastest-traversal) build setting, the counterpart of the Vulkan backends' "prefer fast trace"; build time stays outside the measured scope.
- Q: Must the viewer keep working when run from outside its build folder or copied elsewhere? → A: No; the build tree is the only supported location in this feature. Paths to the HIPRT sources and the HIP runtime are fixed at build time, so the binary works on the build machine from any current directory but is not relocatable. No install or packaging step.
- Q: How is the GPU for HIPRT chosen when the Vulkan GPU has no HIP counterpart? → A: Superseded by feature 003 (backend and device selection): every backend reports its own device list and the user picks the device in the UI. HIPRT lists HIP devices; its default is the device matching the current render GPU by PCI bus id, otherwise the first discrete HIP device, and the device name is always visible in Stats.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Render with the HIPRT backend (Priority: P1)

A user opens an OBJ model with the HIPRT backend active and sees the same world-space normals
image, from the same camera, as the two Vulkan backends: same shapes, same face colors, same
background, same framing. Opening files, orbiting and moving the camera, and the render-time
display work unchanged.

**Why this priority**: HIPRT is the backend the project set out to compare against the Vulkan
ray tracing paths on AMD hardware; without it the viewer compares only two flavours of Vulkan.

**Independent Test**: Start with `--backend hiprt`, open `tests/data/cube.obj`, confirm the cube
looks like the Vulkan runs (+X red-ish, +Y green-ish, +Z blue-ish, dark gray background) and
that the comparison script reports PASS against a Vulkan dump of the same model.

**Acceptance Scenarios**:

1. **Given** HIPRT is active and the scene is empty, **When** the viewport is shown, **Then** it
   shows only the background color, identical to the Vulkan backends.
2. **Given** HIPRT is active, **When** the user opens a valid OBJ file, **Then** the model appears
   centered and normalized, colored by world-space normal, as with the Vulkan backends.
3. **Given** the same scene and camera, **When** a frame is rendered by HIPRT and by either
   Vulkan backend, **Then** at least 99.9% of pixels agree within 2/255 per channel and no pixel
   differs by more than 8/255 per channel.
4. **Given** HIPRT is active, **When** the user orbits and moves the camera, **Then** the view
   updates continuously with the same controls.
5. **Given** HIPRT is active, **When** a file fails to load, **Then** the error is reported and
   the scene stays unchanged, as with the other backends.
6. **Given** several objects are loaded, **When** HIPRT renders, **Then** every object is
   visible with its own placement, as with the Vulkan backends.

---

### User Story 2 - Kernel compilation on first use (Priority: P2)

The first time the HIPRT backend is used on a machine (or after the viewer or GPU driver
changes), its ray tracing kernels have to be compiled, which can take tens of seconds. The user
sees that this is happening and is not left with a frozen, unexplained window; the next start
reuses the compiled kernels and is fast.

**Why this priority**: A silent half-minute stall on first use looks like a hang; a persistent
cache turns it into a one-time cost.

**Independent Test**: Delete the kernel cache, start with `--backend hiprt`: the viewport shows a
"Compiling HIPRT kernels…" indication, then renders. Restart: the backend is ready within a
couple of seconds and no compilation indication is shown.

**Acceptance Scenarios**:

1. **Given** no compiled kernels are cached, **When** the HIPRT backend is created (at startup
   or by a switch), **Then** the viewport shows "Compiling HIPRT kernels…" before the window
   stalls for the compilation, and rendering starts when it finishes.
2. **Given** compiled kernels are cached from a previous run, **When** the HIPRT backend is
   created, **Then** it is ready within 3 seconds on the dev machine and no compilation
   indication is shown.
3. **Given** compilation fails (for example, a broken driver installation), **When** the backend
   is created, **Then** the failure is reported with the reason and the viewer falls back
   exactly as a failed backend switch does (previous backend restored, scene kept).
4. **Given** the cache directory cannot be written, **When** kernels are compiled, **Then** the
   backend still works for this run and a warning is logged.

---

### User Story 3 - Compare HIPRT with the Vulkan backends (Priority: P3)

The user switches between HIPRT and the Vulkan backends on a loaded scene and reads the GPU
trace time of each. The HIPRT time describes the same thing — the GPU time of the per-frame
ray dispatch, in milliseconds — so the three numbers can be compared.

**Why this priority**: The comparison is the project's purpose; it depends on Stories 1 and 2.

**Independent Test**: Load a 1M-triangle model, hold the camera still, read the average trace
time with each of the three backends; each is labeled with its backend name, uses the same units
and format, and is stable within ±10% of its median over ten readings.

**Acceptance Scenarios**:

1. **Given** HIPRT is active, **When** frames are rendered, **Then** the Stats panel shows `GPU
   trace time (avg 0.5 s)` and `FPS` for HIPRT, with the same labels and units as the Vulkan
   backends.
2. **Given** a scene is loaded, **When** the user switches to HIPRT and back to a Vulkan backend,
   **Then** the scene, object count and camera are unchanged and statistics are reset at each
   switch, as in feature 002.
3. **Given** HIPRT is active, **When** the user measures the trace time, **Then** it covers only
   the ray dispatch: acceleration structure builds, kernel compilation, the frame transfer to
   the display and UI drawing are excluded.

---

### User Story 4 - Machines without HIP or without a matching GPU (Priority: P4)

On a machine without ROCm/HIP, the project still configures, builds and runs; the HIPRT backend
is simply absent from the selector. On a machine with HIP but where no HIP device corresponds
to the GPU the viewer chose, HIPRT is listed but disabled with the reason.

**Why this priority**: The viewer must stay usable for everyone on the team, including on
NVIDIA-only or ROCm-less machines; this is a constitution requirement.

**Independent Test**: Configure the build with the HIPRT option off (or on a machine without
HIP): the selector shows only the two Vulkan backends and everything of features 001/002
passes. With HIP present but the chosen GPU not visible to HIP, the selector shows HIPRT
disabled with a reason naming the GPU.

**Acceptance Scenarios**:

1. **Given** the build was made without HIPRT (option off or no HIP found), **When** the viewer
   starts, **Then** the selector lists only the Vulkan backends and `--backend hiprt` yields the
   "unknown backend" message.
2. **Given** HIPRT is built in but the HIP runtime is not installed on the machine, **When** the
   viewer starts, **Then** HIPRT is listed as unsupported with the reason "HIP runtime not
   found", and the viewer otherwise behaves as in feature 002.
3. **Given** HIP is installed but no HIP device matches the current render GPU, **When** the
   user selects HIPRT, **Then** it runs on the first discrete HIP device and the Stats panel
   names that device; with no discrete HIP device at all it is listed as unsupported.
4. **Given** the build is configured, **When** HIP is found, **Then** the configuration output
   states that the HIPRT backend is enabled and which HIP installation it uses.

---

### Edge Cases

- **First run takes very long** (slow CPU, cold cache): the indication stays visible; there is
  no timeout. A stall of up to a minute is acceptable on the first run only.
- **Cache from an older driver version or a rebuilt viewer**: stale entries are ignored and
  recompiled; the cache is keyed so that old entries never produce wrong images.
- **HIPRT device differs from the viewport's GPU**: allowed; the frame goes through the CPU path
  like every other backend.
- **Integrated AMD GPU visible to HIP**: listed by HIPRT but disabled in the device selector
  (device policy); never chosen by default.
- **Switch to HIPRT while kernels still need compiling**: the switch overlay is replaced by the
  compiling indication; the window may stall; on success rendering resumes with HIPRT.
- **Out of GPU memory when adding an object**: treated as a failed switch / failed load as in
  feature 002.
- **Very large viewport**: HIPRT allocates its frame buffer on resize like the Vulkan backends;
  failure to allocate is reported as a render error.

## Requirements *(mandatory)*

### Functional Requirements

**Backend**

- **FR-001**: The viewer MUST provide a third backend, "HIPRT", behind the same backend interface
  as the Vulkan backends, with display name `HIPRT` and command-line id `hiprt`, listed third in
  the selector.
- **FR-002**: For the same scene and camera, the HIPRT backend MUST produce an image matching the
  Vulkan backends' image: at least 99.9% of pixels within 2/255 per channel and no pixel beyond
  8/255 per channel. The pixel meaning (flat world-space normal mapped to RGB, background 0.1
  gray, alpha 1.0, both faces hit, no normal flipping) is the one fixed in feature 001.
- **FR-003**: The HIPRT backend MUST deliver its frame in the same RGBA32F buffer format through
  the same CPU transfer path to the viewport as the other backends, with no conversion.
- **FR-004**: The HIPRT backend MUST measure the GPU time of its per-frame ray dispatch only, with
  GPU timing events, in milliseconds, with the same exclusions as the Vulkan backends
  (acceleration structure builds, kernel compilation, frame transfer, UI).
- **FR-004a**: The HIPRT backend MUST build its acceleration structures with the highest-quality
  (fastest-traversal) setting, matching the Vulkan backends' "prefer fast trace" choice, so that
  the trace times compare like for like.
- **FR-005**: The HIPRT backend MUST be creatable and destroyable at runtime like the other
  backends, taking part in the selector and in switching (feature 002) without changes to the
  switching rules.
- **FR-006**: The HIPRT backend MUST report its own device list (the GPUs visible through HIP)
  in the viewer's common device description, so that the device selector of feature 003 applies
  to it unchanged. Its default device MUST be the HIP device matching the current render GPU by
  PCI bus id, otherwise the first discrete HIP device; with no usable HIP device the backend is
  reported as unsupported with the reason.

**Kernel compilation and cache**

- **FR-007**: Ray tracing kernels MUST be compiled at first use and stored in a cache directory
  next to the executable (inside the build output folder); later runs of the same build MUST
  reuse the cached kernels without recompiling when nothing relevant changed.
- **FR-008**: While kernels compile, the viewport MUST show "Compiling HIPRT kernels…" for at
  least one frame before the window stalls; the stall ends when compilation finishes or fails.
- **FR-009**: Compilation failure MUST be reported with the reason and handled as a failed backend
  creation (feature 002: previous backend restored, scene kept; at startup: next backend in list
  order).
- **FR-010**: An unwritable cache directory MUST NOT prevent rendering; a warning is logged and
  kernels are compiled in memory for the run.

**Build and availability**

- **FR-011**: The build MUST offer an option, on by default, that enables the HIPRT backend; with
  the option off, or when no HIP installation is found, the project MUST still configure, build
  and pass all tests, and the backend MUST be absent from the selector and from the command-line
  ids.
- **FR-012**: With the backend built in, a missing HIP runtime at run time MUST be reported as the
  backend being unsupported ("HIP runtime not found"), never as a startup failure.
- **FR-013**: The configuration output MUST state whether the HIPRT backend is enabled and which
  HIP installation is used.
- **FR-013a**: The viewer MUST find the HIP runtime and the HIPRT sources it needs at run time
  without user-set environment variables when started from any current directory on the build
  machine; running a copied binary elsewhere is not supported.

**Comparison**

- **FR-014**: The scripted frame comparison of feature 002 MUST apply to HIPRT: `--backend hiprt`
  selects it at startup and a dump of its frame compares against a Vulkan dump with the same
  script and thresholds.

**Out of scope**

- **FR-015**: The feature MUST NOT include: changes to the device selector of feature 003 beyond
  providing HIPRT's device list, object editing, NVIDIA/CUDA support
  for HIPRT, precompiled (bitcode) kernels, or changes to the image definition or to the Vulkan
  backends' behaviour.

### Key Entities

- **HIPRT backend**: Third entry of the backend list; reports its own device list (feature 003
  device selection) and the default device rule of FR-006.
- **Kernel cache**: Directory of compiled ray tracing kernels next to the executable, keyed by
  GPU; read on backend creation, written after a compilation; discarded with the build output.
- **Compilation state**: An in-progress indication, shown while kernels compile; outcome success
  or failure with a reason.
- **Backend availability** (feature 002): gains the reasons "HIP runtime not found" and "no
  discrete HIP device".

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: For the reference cube and a 1M-triangle model, HIPRT's image agrees with each
  Vulkan backend's image on at least 99.9% of pixels within 2/255 per channel, with no pixel
  beyond 8/255, as reported by the comparison script.
- **SC-002**: With cached kernels, the HIPRT backend is ready (first frame rendered) within 3
  seconds of being selected on the dev machine; without a cache, within 90 seconds, with the
  compiling indication visible first.
- **SC-003**: Switching among the three backends ten times in a row on a 1M-triangle scene
  completes without any error message and with the viewer's memory use after the tenth switch
  within 10% of its use after the first.
- **SC-004**: With the camera still, HIPRT's displayed trace time stays within ±10% of its median
  over ten readings and carries the same label format and units as the Vulkan backends.
- **SC-005**: A build with the HIPRT option off, and a build on a machine without HIP, pass every
  test and manual scenario of features 001 and 002 unchanged.
- **SC-006**: On the dev machine, the HIPRT backend appears supported in the selector without
  any environment variable set by the user.

## Assumptions

- HIPRT 3.2.0 was verified on the dev machine (AMD Radeon RX 6800M, ROCm 7.16 from a TheRock
  build): it builds, its own tests pass, kernels compile at run time and are cached.
- The HIP installation used by the build is the one found at configuration time (through the
  usual ROCm/HIP environment variables or standard paths); the viewer finds the HIP runtime
  library and the HIPRT sources at run time through paths fixed at build time, so no user-set
  environment variable is needed (SC-006). The binary is tied to the build machine and build
  tree (see Clarifications); it is not relocatable in this feature.
- The cache lives next to the executable (build output folder), so each build has its own cache
  and deleting the build directory also clears it; it is excluded from version control.
- The default-device match uses the PCI bus id reported by both APIs; on the dev machine the
  discrete GPU is visible to both. The device selector itself comes from feature 003.
- Kernel compilation blocks the viewer (same policy as backend switching); a background
  compilation is not required.
- Precompiled (bitcode) kernels are explicitly out of scope for now; they are a possible later
  optimization of the first-run time.
- Naming HIPRT in this spec is a scope statement (the constitution lists it as a backend), not an
  implementation choice.
