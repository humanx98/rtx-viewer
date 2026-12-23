# Feature Specification: Windows Support

**Feature Branch**: `006-windows-support`

**Created**: 2026-12-23

**Status**: Draft

**Input**: User description: "Port rtx-viewer to Windows so that Linux and Windows are both first-class platforms. Linux must keep building and behaving as before. Suggested phasing: first the Windows build with both Vulkan backends on the CPU frame path, then the GPU frame path with the native handles of Windows, then the HIPRT backend on Windows."

## Clarifications

### Session 2026-12-23

- Q: Which parts of the port belong to this feature: the Vulkan backends on the CPU frame path, the
  GPU frame path, the HIPRT backend? → A: All three, delivered in this order as separate stages,
  each of which leaves a working viewer.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Build, test and view a model on Windows (Priority: P1)

A developer clones the repository on a Windows 11 machine with a discrete ray tracing GPU, follows
the README, and gets a working viewer: the project configures, builds without warnings, the unit
tests pass, and the application opens a window and renders an OBJ model with either Vulkan backend.
Everything they know from Linux (panels, controls, command-line options, environment variables,
frame dumps) works the same way.

**Why this priority**: Without it nothing else can be used or tested on Windows. It is a useful
viewer on its own, even if every frame travels through the CPU.

**Independent Test**: On a clean checkout, run the documented commands, then start the viewer with
the sample cube; the model is visible, the camera moves, and frame dumps of the two Vulkan backends
match each other within the project's image tolerance.

**Acceptance Scenarios**:

1. **Given** a Windows 11 machine with the documented prerequisites, **When** the developer runs
   the documented configure and build commands, **Then** the build finishes with no warnings from
   project code.
2. **Given** a finished build, **When** the unit tests are run, **Then** all of them pass without
   needing a GPU or a display.
3. **Given** a finished build, **When** the viewer is started with a model on the command line,
   **Then** the model is rendered in the viewport by the default backend on the discrete GPU.
4. **Given** the viewer is running, **When** the user opens a model through the file dialog,
   including a path with non-ASCII characters (for example a Ukrainian folder name), **Then** the
   model loads, and its name is shown correctly in the UI.
5. **Given** the viewer is running, **When** the user switches between the Vulkan backends or moves
   the viewport to another GPU, **Then** the switch succeeds as it does on Linux.
6. **Given** a prerequisite is missing, **When** the project is configured, **Then** the error names
   the missing item and how to get it on Windows, and mentions no Linux package.

---

### User Story 2 - Frames stay on the GPU on Windows (Priority: P2)

With the renderer and the viewport on the same GPU, frames reach the screen without passing through
system memory, with the same three levels, self-checks, controls and options as feature 005.

**Why this priority**: The copy through the CPU dominates the frame time, so the frame rate on
Windows is not comparable with Linux until this path works. The viewer is usable without it.

**Independent Test**: Start with the default devices; the Stats panel shows `Frame path: GPU`; a
frame dump equals the one taken with `--frame-path cpu`; injected failures fall back as on Linux.

**Acceptance Scenarios**:

1. **Given** both sides run on the same GPU and the self-checks passed, **When** frames are
   rendered, **Then** the GPU path is used and dumps are identical to those of the CPU path.
2. **Given** a level that the driver or runtime does not support, **When** the viewer decides the
   path, **Then** the level is shown as unavailable with the reason and the next lower level is used.
3. **Given** repeated backend and device switches, **When** ten switches are done, **Then** no
   error occurs and neither memory use nor the number of open system handles keeps growing.

---

### User Story 3 - HIPRT backend on Windows (Priority: P3)

A developer with a HIP installation on Windows gets the third backend: it is detected when the
project is configured, listed in the UI, and renders the same image as the Vulkan backends. Without
HIP the project builds and runs with the two Vulkan backends.

**Why this priority**: Comparing HIPRT with Vulkan is a goal of the project, but it needs an extra
SDK and builds on the two stories above.

**Independent Test**: Configure with HIP present and start with `--backend hiprt`; the dump matches
the Vulkan dump within tolerance. Configure with the backend switched off; the viewer runs without it.

**Acceptance Scenarios**:

1. **Given** HIP is installed, **When** the project is configured, **Then** the output states that
   the HIPRT backend is enabled, with the version and location found.
2. **Given** the HIPRT backend is built, **When** it is selected, **Then** the model is rendered and
   the measured time is shown in the same units and with the same scope as for the other backends.
3. **Given** HIP is absent at build time, **When** the project is built and run, **Then** the
   backend is missing from the list and everything else works.
4. **Given** the backend was built but the HIP runtime is missing at run time, **When** the viewer
   starts, **Then** HIPRT is shown as unsupported with the reason and the viewer keeps working.

---

### User Story 4 - Linux is not affected (Priority: P1)

A developer on Linux updates to this version and notices nothing: same prerequisites, same
commands, same behaviour, same options.

**Why this priority**: Both platforms are first-class; a port that breaks the existing platform is
not acceptable.

**Independent Test**: On Linux, run the documented build, the unit tests and the scripted checks of
features 001-005 and compare with their validation records.

**Acceptance Scenarios**:

1. **Given** a Linux machine set up for feature 005, **When** this version is configured, built and
   tested with the same commands, **Then** the results are the same as before.
2. **Given** the change is reviewed, **When** Linux could not be tested by the author, **Then** the
   validation record says so and lists the exact checks still to be run there.

### Edge Cases

- Model paths, the executable's folder and the dump file contain spaces or non-ASCII characters.
- The machine has an integrated and a discrete GPU, and the window is on a display that is driven by
  the integrated one.
- The window is minimised (its drawable size becomes zero) and restored.
- The sources are checked out with Windows line endings; builds, embedded shaders and tests still work.
- Overlay software injects itself into the viewer; the viewer does not depend on it or fail on it.
- The executable is started outside a developer command prompt.

## Requirements *(mandatory)*

### Functional Requirements

**Scope**

- **FR-001**: The feature MUST deliver all four user stories, in the order build with both Vulkan
  backends, GPU frame path, HIPRT backend. After each stage the viewer MUST build, pass its tests
  and render on Windows, with the parts not yet ported shown as unavailable.

**Build and tests**

- **FR-002**: The project MUST configure, build and test on Windows 11 x64 with the same documented
  preset names as on Linux.
- **FR-003**: Project code MUST build without warnings on both platforms, with warnings treated as
  errors.
- **FR-004**: Configuration MUST check only the prerequisites of the current platform and MUST name
  a missing one together with the way to install it on that platform.
- **FR-005**: The full unit test suite MUST pass on Windows without a GPU, a display or a GPU runtime.
- **FR-006**: The formatting and static analysis checks MUST be runnable on Windows.

**Behaviour**

- **FR-007**: All user-visible behaviour of features 001-005 MUST be the
  same on Windows: panels, controls, options, environment variables, messages, scripted hooks.
- **FR-008**: Files with non-ASCII names MUST load from the command line and from the file dialog,
  and their names MUST be displayed correctly.
- **FR-009**: A capability that is not available on Windows MUST be shown as unavailable with a
  reason, not hidden and not failing.
- **FR-010**: The viewer MUST run from the build tree without manual copying of files and without a
  developer command prompt.

**GPU frame path on Windows**

- **FR-011**: The three levels, self-checks, fallbacks, controls and options of feature 005 MUST
  work on Windows for every backend, as far as the driver and runtime support them.
- **FR-012**: Every shared system handle MUST be released exactly once, also on failure paths.

**HIPRT on Windows**

- **FR-013**: The HIPRT backend MUST be detected, built and usable on Windows under the same rules
  as on Linux (feature 004), including building without HIP and starting without its runtime.

**Linux and documentation**

- **FR-014**: Linux prerequisites, commands and behaviour MUST NOT change.
- **FR-015**: The README MUST document prerequisites, build, test and run for both platforms.
- **FR-016**: The validation record MUST state for each check on which platform it was run, and list
  the checks that remain to be run on Linux.

**Out of scope**

- **FR-017**: The feature MUST NOT include macOS, an installer or relocatable package, 32-bit or ARM
  builds, new rendering features, or changes to the image or to what is measured.

### Key Entities

- **Platform**: Linux or Windows; decides the prerequisites, the compiler and the kind of system
  handle used to share frames. It has no influence on the image or on the measurement scope.
- **Shared frame handle**: a reference to frame memory or to a synchronisation object that one side
  gives to the other; it has exactly one owner at a time and a kind that depends on the platform.
- **Validation record**: the list of checks with result and platform, including those not yet run.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A developer with the prerequisites installed gets from a clean checkout to a rendered
  model on Windows with at most five documented commands.
- **SC-002**: 100 % of the unit tests pass on Windows, and the build reports zero warnings from
  project code.
- **SC-003**: For the cube, the two-object scene and the large sample model, dumps of all three
  backends agree on Windows: at least 99.9 % of pixels within 2/255 and none beyond 8/255 (the
  deviation recorded for the large model in feature 004 is accepted).
- **SC-004**: Ten consecutive backend switches complete without an error, with memory use after the
  tenth within 10 % of the first full cycle.
- **SC-005**: Dumps through the GPU and CPU paths are identical, and
  the frame rate on the GPU path is at least 3 times that of the CPU path for the cube scene.
- **SC-006**: The Linux checks that could not be run are listed one by one, so that running them
  needs no further analysis.

## Assumptions

- The reference machine is a Windows 11 laptop with a Radeon RX 6800M and an integrated Radeon GPU,
  the same GPU that the earlier features were validated with on Linux.
- Linux cannot be tested on this machine; Linux checks are run by the owner afterwards.
- The viewer stays a developer tool that runs from its build tree, as on Linux; it keeps its console
  output on Windows.
- Drivers may support fewer sharing features on Windows than on Linux or more; the existing
  self-checks decide this at run time.
