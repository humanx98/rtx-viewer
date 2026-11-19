---

description: "Task list for feature 004: HIPRT Backend"
---

# Tasks: HIPRT Backend

**Input**: Design documents from `specs/004-hiprt-backend/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included. Constitution VIII requires Catch2 tests for CPU logic (registry over
per-backend device lists, HIP device description, frame matrix); GPU behaviour is validated with
the scripted dumps and hooks of [quickstart.md](quickstart.md). Write each test task before the
implementation it covers and confirm it fails first. Unit tests must keep passing with
`RTX_ENABLE_HIPRT=OFF` and without ROCm.

**Organization**: Tasks are grouped by user story so each story can be implemented and checked on
its own.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: User story the task belongs to (US1–US4)
- Every task names the exact file(s) it touches

## Path Conventions

Single CMake project at the repository root: `src/<module>/`, `kernels/hiprt/`, `third_party/`,
`tests/unit/` (see the Project Structure in [plan.md](plan.md)).

## Project-wide rules for every task

- Rules of features 001–003 still apply (C++23 `-Werror`, `std::expected`, no backend types in
  shared headers, RGBA32F frame through the CPU, timing around the dispatch only).
- HIP / HIPRT / Orochi types and headers appear only in `src/render/hiprt/*.cpp` and
  `src/render/hiprt/hiprt_internal.hpp` / `hip_runtime.hpp` (internal headers, never included
  from outside the directory).
- Configure on the dev machine with
  `cmake --preset debug -DHIP_PATH=/home/humanx98/my_space/code/therock-tarball/install`
  (cached afterwards). After every phase: `cmake --build --preset debug`, `ctest --preset
  debug`, `format-check` and `tidy` stay clean; `tests/isolation_check.cmake` is part of
  `ctest`.
- The constitution's note for backend changes: this feature adds a backend and changes no
  behaviour of the Vulkan backends (Principles II, IV); the registry generalisation treats all
  three identically.

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: The submodule, HIP detection, third-party build target and quality-gate entries.

- [X] T001 Add the submodule `third_party/HIPRT` (`git submodule add https://github.com/GPUOpen-LibrariesAndSDKs/HIPRT third_party/HIPRT`, checkout `0629d08` = tag `3.2.0.ceba893`, `git submodule update --init --recursive`); add it to `.gitmodules` (done by git) and to `_rtx_submodules` in `cmake/ThirdParty.cmake` as optional: its absence fails configuration only when `RTX_HAVE_HIPRT` is ON (message names the submodule command).
- [X] T002 [P] Create `cmake/FindHipRuntime.cmake` per [contracts/build.md](contracts/build.md): `option(RTX_ENABLE_HIPRT "Build the HIPRT backend (needs ROCm/HIP)" ON)`; HIP root = first of `HIP_PATH` (cache variable), `$ENV{HIP_PATH}`, `$ENV{ROCM_PATH}`, `/opt/rocm` that contains `lib/libamdhip64.so` and `lib/libhiprtc.so`; sets `RTX_HAVE_HIPRT` (ON/OFF), `RTX_HIP_ROOT`, `RTX_HIP_LIB_DIR`; prints `HIPRT backend: enabled (HIP runtime at <root>)` or `HIPRT backend: disabled (<option off | HIP runtime not found: looked in …>; pass -DHIP_PATH=<rocm root> to enable)`; never fails configuration. Include it from `CMakeLists.txt` after `FindVulkanTools`.
- [X] T003 [P] Create `cmake/EmbedText.cmake` with `rtx_embed_text(TARGET <t> FILE <path> SYMBOL <ns::name>)`: a custom command that generates `<binary>/generated/<name>.cpp` defining `extern const char* const <name>` (or `std::string_view`) from the file content (CMake `file(READ)` + escaping, or a `-P` script), re-run when the file changes; add the generated file to the target. Include it from `CMakeLists.txt`.
- [X] T004 Add `rtx_hiprt_lib` to `third_party/CMakeLists.txt` (depends on T001, T002; guarded by `if(RTX_HAVE_HIPRT)`): generate `${CMAKE_BINARY_DIR}/generated/hiprt/hiprt/hiprt.h` and `hiprtew.h` from `third_party/HIPRT/hiprt/hiprt.h.in` / `hiprtew.h.in` replacing `@HIPRT_VERSION_STR@` with `"03002"` computed from `third_party/HIPRT/version.txt` (major*1000+minor, zero-padded to 5 digits); STATIC library from `third_party/HIPRT/hiprt/*.cpp` (excluding `hiprt/bitcodes/`), `contrib/Orochi/Orochi/*.cpp`, `contrib/Orochi/contrib/hipew/src/*.cpp`, `contrib/Orochi/ParallelPrimitives/*.cpp`; `cxx_std_17`; `-w` (directory default); defines `HIPRT_ROOT_DIRECTORY="${CMAKE_SOURCE_DIR}/third_party/HIPRT"`, `__HIP_PLATFORM_AMD__`; SYSTEM include dirs `${CMAKE_BINARY_DIR}/generated/hiprt`, `third_party/HIPRT`, `third_party/HIPRT/contrib/Orochi` (PUBLIC); links `${CMAKE_DL_LIBS}`, `Threads::Threads`; alias `hiprt::hiprt`. Verify `cmake --build --preset debug --target rtx_hiprt_lib` succeeds with GCC 15 (if `HIPRT_API` needs `HIPRT_EXPORTS` for a static build, add the define and note it in research R1).
- [X] T005 [P] Extend `tests/isolation_check.cmake`: add `render/hiprt/hiprt_renderer.hpp` and `render/hiprt/support.hpp` to the shared-header glob and the patterns `hip[A-Z]`, `hiprt[A-Z]`, `oro[A-Z]`, `hip_runtime`, `hiprt\\.h` to `_forbidden_patterns`; extend `cmake/QualityGates.cmake` format globs with `${CMAKE_SOURCE_DIR}/kernels/*.h` (tidy globs unchanged: device code is not tidy-checked).

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Backend-neutral changes every story needs: error code, capability bit, registry over
per-backend device lists, pure HIP device description, runtime loading and the application
wiring to the generalised registry (works with the two Vulkan backends before HIPRT exists).

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [X] T006 [P] Add `ErrorCode::Hip` to `src/core/error.hpp` (comment: HIP / HIPRT runtime failure, message `<api call> failed: <error name>`).
- [X] T007 [P] Add `DeviceCapabilities::Hip = 1U << 9` to `src/render/device_info.hpp` ("set on every device reported through HIP") and its reason text `HIP device` to `capabilityName` in `src/render/device_selection.cpp` (so a non-HIP device evaluated against HIPRT reads `Missing HIP device`).
- [X] T008 [P] Write `tests/unit/hiprt_support_tests.cpp` per [data-model.md](data-model.md): `describeHipDevice(1, {name "AMD Radeon RX 6800M", integrated false, pci 0/3/0, runtimeVersion 71600000})` → `id 1`, `vendorId 0x1002`, `type Discrete`, `apiVersion == makeApiVersion(7, 16)`, `capabilities == Hip`, `identity.pci == PciAddress{0, 3, 0, 0}`, zero uuid; `integrated true` → `DeviceType::Integrated`; `sameDevice` between that info and a Vulkan-style info with the same PCI → true; `frameMatrix(glm::translate(…) * glm::scale(…))` → row-major 3×4 with `m[r*4+c] == placement[c][r]` (check translation lands in `m[3]`, `m[7]`, `m[11]`). Add the file to `rtx_unit_tests` in `tests/CMakeLists.txt` and link `rtx_hiprt_support`.
- [X] T009 Create `src/render/hiprt/support.hpp` and `src/render/hiprt/support.cpp` (depends on T007, T008) with `struct HipDeviceDescription { std::string name; bool integrated; std::uint32_t pciDomain, pciBus, pciDevice; std::uint32_t runtimeVersion; }`, `DeviceInfo describeHipDevice(std::uint32_t ordinal, const HipDeviceDescription&)` and `std::array<float, 12> frameMatrix(const glm::mat4&)` (no HIP types); add the always-built STATIC library `rtx_hiprt_support` (`render/hiprt/support.cpp`, PUBLIC `rtx_render_api glm::glm`) to `src/CMakeLists.txt`. Pass T008.
- [X] T010 [P] Rewrite `tests/unit/backend_registry_tests.cpp` per [contracts/registry-and-app.md](contracts/registry-and-app.md): `knownBackends().size() == kBackendCount` and, `#ifdef RTX_HAVE_HIPRT`, the third entry is `Hiprt` / `"HIPRT"` / `"hiprt"` with `preparationText == "Compiling HIPRT kernels…"` and `requirements.required == DeviceCapabilities::Hip`, `parseBackendId("HIPRT") == Hiprt`; `#else parseBackendId("hiprt") == nullopt`; `evaluateBackends(lists)`: Vulkan lists with a capable discrete device → supported; a list with `unavailableReason = "HIP runtime not found"` → unsupported with that reason; a list with only an integrated HIP device → unsupported with `…: Integrated GPU`; a backend missing from `lists` → `No devices`; `chooseStartupBackend(lists, nullopt)` → first backend in list order with a selectable device and its `pickDefaultDevice`; `preferred = Hiprt` with a selectable HIP device (HIPRT build only) → HIPRT on that device; preferred unsupported → fallback in list order; nothing selectable → error naming every backend. Keep the 002 cases that still apply (list order, cli ids, startup choice on the Vulkan-only lists).
- [X] T011 Generalise `src/render/backend_registry.hpp` and `src/render/backend_registry.cpp` (depends on T007, T010): `BackendId::Hiprt` and the HIPRT `BackendDescriptor` (`"HIPRT"`, `"hiprt"`, `required = Hip`, `requireDiscrete = true`, `preparationText = "Compiling HIPRT kernels…"`) under `#ifdef RTX_HAVE_HIPRT`; `BackendDescriptor::preparationText` (`""` for the Vulkan entries); `inline constexpr std::size_t kBackendCount`; `struct BackendDeviceList { BackendId id; std::vector<DeviceInfo> devices; std::string unavailableReason; }`; `evaluateBackends(std::span<const BackendDeviceList>)` and `chooseStartupBackend(std::span<const BackendDeviceList>, std::optional<BackendId>)` per the contract (remove the single-device overloads). `rtx_render_api` gets the PUBLIC compile definition `RTX_HAVE_HIPRT=1` when enabled (`src/CMakeLists.txt`). Pass T010.
- [X] T012 Create the internal runtime layer `src/render/hiprt/hiprt_internal.hpp` (includes `<hiprt/hiprt.h>`, `<Orochi/Orochi.h>`, defines `RTX_HIP_TRY(expr, what)` / `RTX_HIPRT_TRY` returning `core::Error{Hip, "<what> failed: <oroGetErrorString | hiprt error code>"}`) and `src/render/hiprt/hip_runtime.hpp` / `hip_runtime.cpp` (depends on T004, T006, T009): a process-wide lazily initialised `HipRuntime` that calls `oroInitialize(ORO_API_HIP, 0, hipPaths, hiprtcPaths)` with `{"<RTX_HIP_LIB_DIR>/libamdhip64.so", "libamdhip64.so", nullptr}` / `{"<RTX_HIP_LIB_DIR>/libhiprtc.so", "libhiprtc.so", nullptr}` (`RTX_HIP_LIB_DIR` compile definition), then `oroInit(0)`, `oroGetDeviceCount`, `oroGetDeviceProperties` (name, integrated, pciDomainID/pciBusID/pciDeviceID, gcnArchName) and `oroRuntimeGetVersion` into `HipDeviceDescription`s + `describeHipDevice`; exposes `std::expected<std::span<const DeviceInfo>, core::Error> devices()` (`HIP runtime not found` when `oroInitialize` fails, `No HIP devices` when the count is 0) and the raw `oroDevice` / `gcnArchName` per ordinal. Add the conditional STATIC library `rtx_hiprt` (`render/hiprt/hip_runtime.cpp`, `render/hiprt/hiprt_renderer.cpp` — T015 creates it, add a stub now; PUBLIC `rtx_render_api rtx_hiprt_support`, PRIVATE `hiprt::hiprt`; define `RTX_HIP_LIB_DIR="${RTX_HIP_LIB_DIR}"`) to `src/CMakeLists.txt`, link it into `rtx-viewer` and set `BUILD_RPATH` of `rtx-viewer` to include `${RTX_HIP_LIB_DIR}`.
- [X] T013 Create the public header `src/render/hiprt/hiprt_renderer.hpp` per [contracts/hiprt-backend.md](contracts/hiprt-backend.md) (depends on T011, T012): `requirements()`, `enumerateHipDevices()`, `kernelCacheDirectory()`, `kernelCacheWarm()`, `createHiprtRenderer(std::uint32_t deviceId)`; implement `requirements`, `enumerateHipDevices` (via `HipRuntime`), `kernelCacheDirectory` (`std::filesystem::read_symlink("/proc/self/exe").parent_path() / "hiprt_cache"`) and `kernelCacheWarm` (directory exists and has ≥ 1 regular file) in `src/render/hiprt/hiprt_renderer.cpp`; `createHiprtRenderer` returns `Error{Hip, "not implemented"}` until T015.
- [X] T014 Rewire the application to per-backend device lists (depends on T011, T013): `src/app/backends.hpp/.cpp` gain `enumerateBackendDeviceLists(const VulkanInstance&)` (Vulkan backends share `instance.devices()`; `#ifdef RTX_HAVE_HIPRT` the HIPRT entry from `hiprt::enumerateHipDevices()`, error → `unavailableReason`) and the `createRenderer` case `BackendId::Hiprt → hiprt::createHiprtRenderer(deviceId)`; `enumerateRendererDevices(backend, instance)` becomes a lookup in `Application::deviceLists_`. In `src/app/application.hpp/.cpp`: member `std::vector<render::BackendDeviceList> deviceLists_` filled once in `initialize()` before the startup choice; `backends_ = evaluateBackends(deviceLists_)` (both startup paths); `chooseStartupBackend(deviceLists_, preferred)`; log lines `HIP device <n>: <name> (<pci>)` or `HIPRT: <unavailableReason>`; `refreshRendererDevices` and `performSwitch::describe` use the cached lists. Verify with `RTX_VIEWER_SWITCH_TEST=4` on `cube.obj` that the two Vulkan backends still switch (`exit=0`, no validation messages) and `ctest` passes.

**Checkpoint**: three backends known (HIPRT listed, unsupported with `not implemented` /
`HIP runtime not found` as appropriate), Vulkan behaviour unchanged, unit tests green in both
configurations.

---

## Phase 3: User Story 1 — Render with the HIPRT backend (Priority: P1) 🎯 MVP

**Goal**: `--backend hiprt` renders the same normals image as the Vulkan backends on the same GPU
and takes part in switching.

**Independent Test**: `--backend hiprt tests/data/cube.obj` dump compares PASS against a
`vulkan-rt` dump; the Stats panel shows `Renderer: HIPRT on AMD Radeon RX 6800M …`.

- [X] T015 [US1] Write the trace kernel `kernels/hiprt/normals.h` per [data-model.md](data-model.md) and research R9: `#include <hiprt/hiprt_device.h>`; `struct ObjectGeometry { const float* positions; const uint32_t* indices; }`; `struct FrameParams { float viewInverse[16]; float projInverse[16]; hiprtScene scene; float4* output; const ObjectGeometry* objects; uint32_t width, height; float4 background; }`; `extern "C" __global__ void normalsKernel(const FrameParams* p)`: pixel = blockIdx/threadIdx (return when outside), `primaryRay` ported verbatim from `shaders/common/rt_uniforms.glsl` (ndc from pixel centre, `viewInverse * (0,0,0,1)`, `projInverse * (ndc, 1, 1)`, normalise `target.xyz / target.w`, `viewInverse * (dir, 0)`), `hiprtRay{origin, 0, direction, 1e6f}`, `hiprtSceneTraversalClosest tr(p->scene, ray, hiprtFullRayMask)`, `hit = tr.getNextHit()`; on hit: `n_obj = cross(p1 - p0, p2 - p0)` from `objects[hit.instanceID]` (indices `3*primID..`, positions 3 floats per vertex), `W = hiprtGetWorldToObjectFrameMatrix(p->scene, hit.instanceID)`, `n_world = normalize(Wᵀ · n_obj)` (column dot products of `W.matrix[r][c]`, r,c < 3), colour `n_world * 0.5 + 0.5`, alpha 1; miss → `background`; write `output[y * width + x]`. Embed it with `rtx_embed_text(TARGET rtx_hiprt FILE kernels/hiprt/normals.h SYMBOL rtx::render::hiprt::kNormalsKernelSource)` in `src/CMakeLists.txt`.
- [X] T016 [US1] Implement `HiprtRenderer` in `src/render/hiprt/hiprt_renderer.cpp` (depends on T012–T015), contract [contracts/hiprt-backend.md](contracts/hiprt-backend.md): `init(deviceId)` validates the id against `evaluateDevices(devices, requirements())`, `oroCtxCreate` + `oroStreamCreate`, `hiprtCreateContext(HIPRT_API_VERSION, {rawCtx, device, hiprtDeviceAMD})`, `hiprtSetLogLevel(error)`, creates `kernelCacheDirectory()` (warning on failure, FR-010), `hiprtSetCacheDirPath`, logs `HIPRT: compiling kernels (cache cold)…` or `HIPRT: kernels loaded from cache` based on `kernelCacheWarm()` before `hiprtBuildTraceKernels(ctx, 1, {"normalsKernel"}, kNormalsKernelSource, "rtx_normals", 0, nullptr, nullptr, 0, nullptr, 1, 1, nullptr, &function_, &module_, true)` (no fast-math option), creates two `oroEvent`s and the `FrameParams` device buffer; builds an empty scene. `addObject`: upload positions (12-byte stride) and `uint32` indices, `hiprtCreateGeometry` + `hiprtBuildGeometry` with `hiprtBuildFlagBitPreferHighQualityBuild` (temporary buffer from `hiprtGetGeometryBuildTemporaryBufferSize`), append `HiprtObject`, rebuild the scene from all objects (`hiprtInstance{hiprtInstanceTypeGeometry, geometry}`, `hiprtFrameMatrix` from `frameMatrix(placement)`, `frameType = hiprtFrameTypeMatrix`, `instanceCount = frameCount = n`, same high-quality flag), upload the `ObjectGeometry` table, `oroStreamSynchronize`; on failure free what was created and keep the previous scene. `render`: ensure output buffer + host `std::vector<glm::vec4>` for `extent`, upload `FrameParams`, `oroEventRecord(start)`, `oroModuleLaunchKernel(function_, ⌈w/8⌉, ⌈h/8⌉, 1, 8, 8, 1, 0, stream, args, nullptr)`, `oroEventRecord(stop)`, `oroEventSynchronize(stop)`, `oroEventElapsedTime`, `oroMemcpyDtoH` into the host vector, return `RenderResult{FrameView, ms}`. Destructor: synchronise, destroy scene, geometries, buffers, events, module (`oroModuleUnload`), `hiprtDestroyContext`, stream, `oroCtxDestroy`. `name()` = `"HIPRT"`, `device()` = the HIP `DeviceInfo`. `createHiprtRenderer` builds it.
- [X] T017 [US1] Scripted image checks of [quickstart.md](quickstart.md) (depends on T016): `--backend hiprt` dumps of `tests/data/cube.obj`, `tests/data/lucy.obj` and the 999 698-triangle sphere compared with `vulkan-rt` and `vulkan-rq` dumps (`result: PASS`, record `within_tolerance` / `max_channel_diff`); fix kernel math until the cube matches (orientation, y flip, normal transform). Record in `specs/004-hiprt-backend/validation.md` (create it).

**Checkpoint**: HIPRT renders identical images; switching RT ↔ RQ ↔ HIPRT works through the
existing UI.

---

## Phase 4: User Story 2 — Kernel compilation on first use (Priority: P2)

**Goal**: A visible "Compiling HIPRT kernels…" frame before the cold-cache stall; warm starts in
≤ 3 s; failures handled like a failed switch.

**Independent Test**: delete `build/debug/src/hiprt_cache`, select HIPRT → overlay text, stall,
image; restart and select again → ready within 3 s, no compiling text.

- [X] T018 [US2] Overlay text in `src/app/application.cpp` (depends on T014, T016): in `uiState()` the switching text becomes `backendDescriptor(target).preparationText` when it is non-empty and `!hiprt::kernelCacheWarm()` (call through a small `app/backends.hpp` helper `kernelCacheWarm(BackendId)` that returns true for Vulkan backends, so `application.cpp` stays free of HIPRT includes), else the existing `Switching to <backend> on <device>…`; the same rule applies at startup when HIPRT is the startup backend (the viewport is created after the renderer today — reorder so the window and one overlay frame appear before a blocking HIPRT creation at startup: create the viewport first, present one frame with the overlay, then build the renderer; keep the Vulkan startup path's behaviour otherwise).
- [X] T019 [US2] Failure handling checks (depends on T018): simulate a compile failure (temporary syntax error in `kernels/hiprt/normals.h`, rebuild) → `Failed to switch to HIPRT on <device>: hiprtBuildTraceKernels failed: …` in Messages, previous backend restored, scene kept; at startup with `--backend hiprt` → falls back to the next backend with the message; make the cache directory read-only (`chmod a-w`) → warning logged, rendering still works. Restore the kernel and permissions.
- [X] T020 [US2] Cold/warm timing per [quickstart.md](quickstart.md): `rm -rf build/debug/src/hiprt_cache`, timed `--backend hiprt` run (log `cache cold`, first frame ≤ 90 s, directory populated), second run (`loaded from cache`, ready ≤ 3 s). Record both times in `specs/004-hiprt-backend/validation.md`.

---

## Phase 5: User Story 3 — Compare HIPRT with the Vulkan backends (Priority: P3)

**Goal**: Same trace-time metric for the three backends; switching among all three is stable.

**Independent Test**: 1M model, camera still: HIPRT's `GPU trace time (avg 0.5 s)` within ±10 %
of its median over ten readings; `RTX_VIEWER_SWITCH_TEST=10` cycles the three backends.

- [X] T021 [US3] Generalise the switch-test hook in `src/app/application.cpp` (depends on T014): `RTX_VIEWER_SWITCH_TEST=<n>` picks the next supported backend in list order after the active one (wrapping), so three backends cycle RT → RQ → HIPRT → RT; update the comment in `src/app/application.hpp` and the README text (T026).
- [X] T022 [US3] Scripted stability and switching checks (depends on T016, T021): `RTX_VIEWER_VALIDATION=1 RTX_VIEWER_SWITCH_TEST=10` on the 1M model → ten switches, no error, RSS after the tenth within 10 % of the first, final dump equal to a plain dump; `RTX_VIEWER_LOG_STATS=1 --backend hiprt` with the camera still for 10 s → ten `stats: HIPRT …` lines within ±10 % of their median. Record in `specs/004-hiprt-backend/validation.md`.

---

## Phase 6: User Story 4 — Machines without HIP or without a matching GPU (Priority: P4)

**Goal**: Builds and runs without ROCm; clear disabled/unsupported states.

**Independent Test**: `-DRTX_ENABLE_HIPRT=OFF` build passes every test and shows two backends;
built in but runtime missing → HIPRT disabled with `HIP runtime not found`.

- [X] T023 [US4] Build-variant checks (depends on T011, T014): `cmake --preset release -DRTX_ENABLE_HIPRT=OFF && cmake --build --preset release && ctest --preset release` → configure line `disabled (option off …)`, all tests pass, `--backend hiprt` → `Unknown backend 'hiprt'`; configure a scratch build dir with `-DHIP_PATH=/nonexistent` (no `/opt/rocm` on the dev machine) → `disabled (HIP runtime not found …)`, builds. Record in `validation.md`; restore the release preset with HIPRT on afterwards.
- [X] T024 [US4] Runtime-missing check (depends on T012): build a scratch debug tree with `-DHIP_PATH` pointing at a copy of the ROCm root whose `lib/libamdhip64.so*` were removed (or a configure-time override `RTX_HIP_LIB_DIR_OVERRIDE` used only for this test) → viewer starts on Vulkan, HIPRT listed disabled with `HIP runtime not found`, `--backend hiprt` → `Backend 'HIPRT' is not supported …; using Vulkan RT pipeline`. Record in `validation.md`.
- [X] T025 [US4] Device-match check (depends on T014, T016): startup log shows the HIP device list with PCI addresses; selecting HIPRT from a Vulkan RX 6800M renderer lands on the HIP RX 6800M (`0000:03:00.0`, `Renderer: HIPRT on AMD Radeon RX 6800M`); the Renderer device list under HIPRT shows Renoir disabled with `Integrated GPU`. Record in `validation.md`.

---

## Phase 7: Polish & Cross-Cutting Concerns

- [X] T026 [P] Update `README.md`: HIPRT section (submodule, `-DHIP_PATH=…`, `RTX_ENABLE_HIPRT`, configure status line, kernel cache location and how to clear it, first-run compile time, `--backend hiprt`, not relocatable), the three-backend switch-test wording and the comparison example with HIPRT.
- [X] T027 [P] Verify `cmake -DSOURCE_DIR=$PWD -P tests/isolation_check.cmake` passes with the new patterns and that `src/render/hiprt/hiprt_renderer.hpp` / `support.hpp` contain no HIP types.
- [X] T028 Run `cmake --build --preset debug --target format tidy`, fix every finding in `src/` and `tests/`; build the `release` preset (HIPRT on) warning-free.
- [X] T029 Final `ctest --preset debug` and the scripted checks once more after the gates; finalise `specs/004-hiprt-backend/validation.md` (automated-gates table, timings, image table, clang-tidy section).
- [X] T030 Mark every task done in `specs/004-hiprt-backend/tasks.md` and add the implementation note to `specs/004-hiprt-backend/plan.md` Complexity Tracking (no deviations, or the ones found).

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: T001 first (submodule); T002, T003, T005 in parallel; T004 after T001/T002.
- **Foundational (Phase 2)**: T006, T007, T008, T010 in parallel; T009 after T007/T008; T011 after T007/T010; T012 after T004/T006/T009; T013 after T011/T012; T014 after T011/T013. Blocks every story.
- **US1 (Phase 3)**: T015 (kernel) in parallel with T012–T014; T016 after T012–T015; T017 last.
- **US2 (Phase 4)**: T018 after T014/T016; T019, T020 after T018.
- **US3 (Phase 5)**: T021 after T014 (can run during US1); T022 after T016/T021.
- **US4 (Phase 6)**: T023 after T011/T014; T024 after T012; T025 after T014/T016.
- **Polish (Phase 7)**: after the desired stories.

### Within Each User Story

- Tests first (T008 before T009, T010 before T011); public header (T013) before the
  implementation (T016); app wiring (T014) before overlay / hook changes (T018, T021);
  scripted validation closes each story.
- Tasks editing the same file are sequential: `src/CMakeLists.txt` (T009, T011, T012, T015),
  `src/app/application.cpp` (T014, T018, T021), `src/render/hiprt/hiprt_renderer.cpp` (T013,
  T016), `tests/CMakeLists.txt` (T008 only), `third_party/CMakeLists.txt` (T004 only).

### Parallel Opportunities

- Setup: T002, T003, T005 together after T001.
- Foundational: T006 + T007 + T008 + T010 together; T015 (kernel) can start as soon as the
  data model is read.
- Stories: T021 and T023 can run while US1 is in progress; T026 + T027 together.

---

## Parallel Example: Foundational Phase

```text
T001 git submodule add … third_party/HIPRT
  ├─ T002 cmake/FindHipRuntime.cmake      ─┐
  ├─ T003 cmake/EmbedText.cmake            ├─ T004 third_party rtx_hiprt_lib (after T001, T002)
  └─ T005 isolation + format globs        ─┘
T006 ErrorCode::Hip | T007 DeviceCapabilities::Hip | T008 hiprt_support tests | T010 registry tests
  → T009 support.cpp → T012 hip_runtime.cpp → T013 public header → T014 app wiring
  → T011 registry (after T010)                                   ↗
T015 kernels/hiprt/normals.h (any time) → T016 HiprtRenderer → T017 image checks
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Phases 1–2 (submodule, build, registry generalisation, runtime loading).
2. Phase 3: kernel + renderer, image equality on the cube.
3. **STOP and VALIDATE**: `compare_frames.py` PASS for HIPRT vs both Vulkan backends; switching
   through the UI.

### Incremental Delivery

- US2 adds the compile indication and failure handling; US3 the three-way switch test and
  stability record; US4 the no-HIP builds and runtime-missing behaviour; Polish closes the
  docs and gates.

### Notes

- Keep every HIP/HIPRT/Orochi include inside `src/render/hiprt/*.cpp` and the two internal
  headers; the isolation check (T005) enforces it.
- Nothing in the Vulkan backends changes; the registry generalisation is behaviour-preserving
  for them (same list order, same startup choice).
- Commit after each phase.
