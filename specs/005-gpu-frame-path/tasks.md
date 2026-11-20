---

description: "Task list for feature 005: GPU-to-GPU Frame Path"
---

# Tasks: GPU-to-GPU Frame Path

**Input**: Design documents from `specs/005-gpu-frame-path/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included. Constitution VIII requires Catch2 tests for CPU logic (frame-path policy,
required-option check, option parsing); GPU behaviour is validated with the scripted dumps,
stats log and switch hooks of [quickstart.md](quickstart.md) in every mode. Write each test task
before the implementation it covers and confirm it fails first.

**Organization**: Tasks are grouped by user story so each story can be implemented and checked on
its own.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: User story the task belongs to (US1–US4)
- Every task names the exact file(s) it touches

## Path Conventions

Single CMake project at the repository root: `src/<module>/`, `tests/unit/` (see the Project
Structure in [plan.md](plan.md)).

## Project-wide rules for every task

- Rules of features 001–004 still apply: C++23 `-Werror`, `std::expected`, no GPU API types in
  shared headers (file descriptors are plain `int`s), RGBA32F frame, timestamps / events around
  the dispatch only, separate logical devices, one `VkInstance`.
- Every change of backend, renderer device, viewport device or frame size goes through the
  controller's drain → re-decide → attach/detach sequence; `detachSharedFrame()` always precedes
  `destroySharedFrames()`.
- Every wait that depends on the other side has a timeout (≤ 1 s in self-checks).
- After every phase: `cmake --build --preset debug`, `ctest --preset debug`, `format-check`,
  `tidy` stay clean; `tests/isolation_check.cmake` is part of `ctest`.

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Constitution amendment, error code, build entries.

- [X] T001 Amend `.specify/memory/constitution.md` Principle III through `/speckit-constitution`: replace "A `Renderer` and the `Viewport` MUST NOT share GPU resources" with the precise rule of research R9 (the only shared resources are the frame memory and the two handover semaphores of the optional GPU path; the CPU path stays mandatory and is the fallback; the GPU path is outside the measured time; imported external memory is bound directly, not through VMA), bump the version to 1.3.0 (MINOR) with today's date and a one-line rationale.
- [X] T002 [P] Add `ErrorCode::Interop` ("external memory / semaphore handover failure") to `src/core/error.hpp` with its `toString` text.
- [X] T003 [P] Add the new sources to `src/CMakeLists.txt`: `render/frame_path.cpp` to `rtx_render_api`; `render/vulkan_common/imported_frame.cpp` to `rtx_vulkan_common`; `viewport/vulkan/shared_frame.cpp` to `rtx_viewport_vulkan`; `app/frame_path.cpp` to `rtx-viewer`; `tests/unit/frame_path_tests.cpp` to `rtx_unit_tests` in `tests/CMakeLists.txt` (create the files as empty placeholders if a later task has not created them yet). Add `render/frame_path.hpp` to the shared-header list of `tests/isolation_check.cmake`.

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: The pure policy, the API-free interface additions, and the export / import
building blocks every story needs.

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [X] T004 [P] Write `tests/unit/frame_path_tests.cpp` per [data-model.md](data-model.md): `decideFramePath` — same GPU + all available + defaults → `onGpu, gpuSync, framesInFlight 1`; different GPUs → CPU with `different GPUs` on all three; buffer unavailable (`check failed: 3 texels differ`) → CPU with that reason, semaphore and pipeline reasons name the missing lower level; semaphore unavailable (`timeout`) → `onGpu && !gpuSync`, `syncReason == "timeout"`, pipeline unavailable `needs shared semaphore`; user turned the buffer off → CPU `turned off`; user pipeline on with everything available → `framesInFlight 2`; options `path = Cpu` → CPU `forced by option` even when available; `framesInFlight = 1` option forces 1 with `forced by option`; reason precedence option → different GPUs → unavailable → turned off. `requiredLevelMissing`: `path = Gpu` on different GPUs → `"--frame-path gpu requested but different GPUs"`; `sync = Semaphore` with the semaphore unavailable → text with the check reason; `framesInFlight = 2` without the semaphore → text; nothing required → nullopt. Option parsing: `parseFramePathOptions({"auto","semaphore","2"})`, invalid values → error.
- [X] T005 Create `src/render/frame_path.hpp` and `src/render/frame_path.cpp` (depends on T004): `InteropLevel`, `LevelAvailability`, `InteropAvailability` (+ `bufferVia`), `FramePathOptions` (`PathOpt`, `SyncOpt`, `framesInFlight`), `InteropUserState`, `FrameConfiguration`, `decideFramePath`, `requiredLevelMissing`, `parseFramePathOptions(std::string_view path, std::string_view sync, std::string_view fif) → std::expected<FramePathOptions, std::string>`, and `describe(const FrameConfiguration&)` → `"GPU, sync semaphore, frames in flight 1"` style text for logs. Pass T004.
- [X] T006 [P] Extend `src/render/renderer.hpp` per [contracts/frame-path-api.md](contracts/frame-path-api.md): `HandleKind`, `SharedFrameHandle`, `FrameSync`, `RenderResult{…, onGpu, slot, frameNumber}`, pure virtuals `attachSharedFrame(std::span<const SharedFrameHandle>)`, `detachSharedFrame()`, and the new signature `render(const CameraData&, Extent2D, const FrameSync* sync)` (keep a non-virtual overload `render(camera, extent)` forwarding `nullptr` so existing callers compile).
- [X] T007 [P] Extend `src/viewport/viewport.hpp` per the same contract: `InteropSupport`, `interopSupport()`, `createSharedFrames(extent, count, exportSemaphores, kind)`, `exportSharedFrames(kind)`, `destroySharedFrames()`, `presentSharedFrame(slot, frameNumber, gpuSync)`, `waitForFrameReads()`, `waitRenderDone(frameNumber, timeout)`, `readbackSharedFrame(slot)`.
- [X] T008 Extend `src/render/vulkan_common/vulkan_device.hpp` and `vulkan_device.cpp` (depends on T002): enable `VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`, `VK_EXT_external_memory_dma_buf` when the physical device offers them (query `enumerateDeviceExtensionProperties`), enable `vk12.timelineSemaphore`, and expose `InteropSupport interopSupport()` (export memory / export semaphores flags, reason text when missing). Apply the same to the viewport's device in `src/viewport/vulkan/present_device.cpp` (its own device creation).
- [X] T009 Create `src/render/vulkan_common/imported_frame.hpp` and `imported_frame.cpp` (depends on T006, T008), per [contracts/interop.md](contracts/interop.md): `ImportedFrame::import(device, dispatch, physicalDevice, span<const SharedFrameHandle>)` → per slot a `VkBuffer` (`VkExternalMemoryBufferCreateInfo{kind}`, usage storage | device address | transfer src/dst) bound to memory from `vkAllocateMemory` with `VkImportMemoryFdInfoKHR` + `VkMemoryDedicatedAllocateInfo` (memory type from `vkGetMemoryFdPropertiesKHR` for dma-buf, the buffer's device-local type for opaque fd), device address; imported timeline semaphores (`vkCreateSemaphore` timeline + `vkImportSemaphoreFdKHR`) when the fds are ≥ 0; `destroy()` in reverse order; closes every fd (success or failure). Errors `Interop` with the failing call.
- [X] T010 Create `src/viewport/vulkan/shared_frame.hpp` and `shared_frame.cpp` (depends on T007, T008): `SharedFrameSet` owning a VMA custom pool with `pMemoryAllocateNext = VkExportMemoryAllocateInfo{OPAQUE_FD | DMA_BUF when supported}`, 1–2 dedicated slot buffers (`VkExternalMemoryBufferCreateInfo`, usage storage | device address | transfer src/dst), two exportable timeline semaphores, `export(kind) → std::vector<SharedFrameHandle>` (`vkGetMemoryFdKHR`, `vkGetSemaphoreFdKHR`, fresh fds), `readback(slot)` (one-off command buffer into a host-cached buffer, fence wait), `signalReadDoneFromHost(value)` (`vkSignalSemaphore`), `waitRenderDone(value, timeout)` (`vkWaitSemaphores`), `slotAddress(slot)`, generation counter, `destroy()`.

**Checkpoint**: policy tested; interfaces compile with the Vulkan backends and the viewport
returning "not supported" stubs; nothing changes at run time yet.

---

## Phase 3: User Story 1 — Frames stay on the GPU (Priority: P1) 🎯 MVP

**Goal**: With the renderer and the viewport on the same GPU, the frame is written in place
and presented without copies, for all three backends, with a shared semaphore when available.

**Independent Test**: `--frame-path gpu --frame-sync semaphore` dumps equal the CPU-path dumps
for every backend; the stats log shows the GPU path and a higher frame rate.

- [X] T011 [US1] Wire the shared frame into the Vulkan renderers (depends on T009): `src/render/vulkan_common/frame_targets.hpp/.cpp` gain `attach(const ImportedFrame*)` / `detach()` and `outputFor(slot)` (imported slot buffer when attached, own output otherwise); `src/render/vulkan_common/vulkan_renderer_base.hpp/.cpp` implement `attachSharedFrame` (device must support import; builds an `ImportedFrame`), `detachSharedFrame` (wait idle, destroy) and `render(camera, extent, sync)`: with `sync == nullptr` the existing path; otherwise output = slot buffer, no readback copy / host barrier, a buffer barrier to `VK_QUEUE_FAMILY_EXTERNAL`, submit with `VkTimelineSemaphoreSubmitInfo` (wait readDone ≥ frameNumber − 1 at the dispatch stage, signal renderDone = frameNumber) when `gpuSync`, fence wait and timestamp read unless `pipelined` (then read the previous frame's timestamps once its fence is signalled; two fences / query pairs alternate), result `onGpu = true`, `pixels` empty, `slot`, `frameNumber`. The uniforms' `outputAddress` points at the slot.
- [X] T012 [US1] Wire the shared frame into the HIPRT renderer in `src/render/hiprt/hiprt_renderer.cpp` (depends on T006): `attachSharedFrame` imports each slot with `oroImportExternalMemory{OpaqueFd, fd, bytes}` + `oroExternalMemoryGetMappedBuffer{0, bytes}` and the two semaphores with `oroImportExternalSemaphore{TimelineSemaphoreFd}` (closing the fds), `detachSharedFrame` destroys them after `oroStreamSynchronize`; `render(camera, extent, sync)`: `FrameParams::output` = mapped slot pointer, `oroWaitExternalSemaphoresAsync(readDone, frameNumber − 1)` when `gpuSync`, events + launch, `oroSignalExternalSemaphoresAsync(renderDone, frameNumber)`, `oroEventSynchronize` + elapsed time unless `pipelined` (two event pairs alternate; previous frame's time), no `hipMemcpyDtoH`. The CPU-path code stays for `sync == nullptr`.
- [X] T013 [US1] Implement the viewport side (depends on T010): `src/viewport/vulkan/present_device.hpp/.cpp` own a `SharedFrameSet`, implement `createSharedFrames` / `exportSharedFrames` / `destroySharedFrames` / `readbackSharedFrame` / `waitRenderDone` / `waitForFrameReads` (CPU wait on the fences of every in-flight slot) / `presentSharedFrame(slot, frameNumber, gpuSync)` (records the slot to draw; `endFrame` adds `VkTimelineSemaphoreSubmitInfo` wait renderDone ≥ frameNumber at FRAGMENT_SHADER and signal readDone = frameNumber when `gpuSync`; without it the fence completion of that submit triggers `signalReadDoneFromHost(frameNumber)`); `src/viewport/vulkan/frame_presenter.hpp/.cpp` draw from `slotAddress` when a shared slot is pending instead of the uploaded frame buffer; `src/viewport/vulkan/vulkan_viewport.cpp` forwards the new `Viewport` methods and `interopSupport()`.
- [X] T014 [US1] Create the controller `src/app/frame_path.hpp` and `src/app/frame_path.cpp` (depends on T005, T011–T013): `FramePathController` with `options`, `userState`, availability cache keyed by (backend, renderer device identity, viewport device identity), `decide(sameGpu)`, `selfCheck(renderer, viewport, camera, scene)` per [contracts/interop.md](contracts/interop.md) (32×32 shared frame, CPU-path reference render, shared-path render, optional GPU wait, read-back, byte comparison, 1 s timeouts, opaque fd then dma-buf, destroy), `apply(renderer, viewport, extent)` (drain → create/export frames at the viewport size for the configuration, attach; or detach + destroy for the CPU path), `drain(renderer, viewport)` (present or discard the pending pipelined frame, `waitRenderDone` + `waitForFrameReads` with timeouts), `beginFrameSync(frameNumber)` / `endFrame` bookkeeping for frames in flight, `onRuntimeFailure(level, reason)` (mark `failed: …`, drop one level, re-apply, log once), `configuration()`, `availability()`, `logDecision()`.
- [X] T015 [US1] Use the controller in `src/app/application.hpp/.cpp` (depends on T014): create it with the parsed options; in `renderScene`: ensure the shared frames match the viewport extent (`apply` on change), `waitForFrameReads()` when `onGpu && !gpuSync`, call `render(camera, extent, sync)` with the frame number / slot, then `presentSharedFrame` (GPU path) or `uploadFrame` (CPU path); with frames in flight 2 present the previous frame's slot; frame dump on the GPU path uses `readbackSharedFrame(slot)`; `performSwitch`, `performViewportRebuild` and the startup path call `drain` before and `selfCheck` + `apply` after (new pair or backend); runtime errors from `render` / `presentSharedFrame` on the GPU path go to `onRuntimeFailure`; `uiState()` fills the interop fields (T017). Keep the CPU path byte-for-byte as today when the configuration is CPU.
- [X] T016 [US1] Scripted checks of [quickstart.md](quickstart.md) for US1 (depends on T015): `--frame-path gpu --frame-sync semaphore` dumps vs `--frame-path cpu` for the three backends on the cube, the 1M sphere and `cube.obj plane.obj` (`max_channel_diff: 0`), self-check log lines (`via opaque fd` or `via dma-buf`), stats-log frame rates (≥ 3× on the cube); fix import / sync issues until all pass. Record in `specs/005-gpu-frame-path/validation.md` (create it).

**Checkpoint**: GPU path with shared semaphore works for vk→vk and hip→vk; CPU path untouched.

---

## Phase 4: User Story 2 — Layered controls with run-time self-checks (Priority: P2)

**Goal**: Three checkboxes with availability, the status lines, the startup options, and the
fallbacks.

**Independent Test**: controls behave per [contracts/ui-cli.md](contracts/ui-cli.md) on one
GPU and on different GPUs; `--frame-path gpu` fails on different GPUs with the reason.

- [X] T017 [P] [US2] UI in `src/ui/main_window.hpp` and `src/ui/main_window.cpp`: `UiState` gains `interop` (availability), `interopState`, `frameConfig`, `interopControlsEnabled`, `interopPossible`; `UiActions` gains `requestedInteropState`; a `SeparatorText("Frame path")` section after the Viewport section with the three checkboxes (each disabled unless idle, available and the previous level effective; label suffix `available (via …)` / `unavailable (<reason>)` / `(forced by option)`, tooltip with the reason), and the lines `Frame path: …`, `Sync: …`, `Frames in flight: …`.
- [X] T018 [US2] Options in `src/app/main.cpp` (depends on T005): `--frame-path`, `--frame-sync`, `--frames-in-flight` (+ `RTX_VIEWER_FRAME_PATH`, `RTX_VIEWER_FRAME_SYNC`, `RTX_VIEWER_FRAMES_IN_FLIGHT`) through `parseFramePathOptions`, usage text, invalid value → exit 2; `StartupOptions` gains `framePath`.
- [X] T019 [US2] Wire the controls and the required-option check in `src/app/application.cpp` (depends on T015, T017, T018): `uiState()` fills the Frame path fields; `frame()` applies `requestedInteropState` when idle (drain → decide → apply, logged); after the startup self-checks `requiredLevelMissing` → log the text and return exit code 1; `stats:` log line appends `| path … sync … fif …`; toggles are ignored (controls disabled) while loading / switching / rebuilding.
- [X] T020 [US2] Fallback checks (depends on T019): run with `--viewport-gpu "Radeon Graphics"` (all unavailable `different GPUs`, CPU path), `--frame-path gpu` there (exit 1 with the message), `--frame-path cpu` on one GPU (`forced by option`), simulate a failing buffer check (temporary env `RTX_VIEWER_INTEROP_FAIL=buffer|semaphore` honoured only in debug builds: the self-check reports a failure) → levels degrade with the reasons, no Messages entry; simulate a runtime failure the same way on frame 100 → `failed: …`, one log line, rendering continues on the lower level. Record in `validation.md`.

---

## Phase 5: User Story 3 — Switching keeps the right path (Priority: P3)

**Goal**: Every backend / device change drains, re-checks and re-applies; frames in flight
survive switches.

- [X] T021 [US3] Frames in flight in the controller and the application (depends on T015): slot alternation, `FrameSync{frameNumber, slot, gpuSync, pipelined = true}`, presenting slot (N − 1) % 2, first iteration renders only, reported trace time is the previous frame's, `drain` presents the pending frame before any change, dump reads the slot being presented. `src/app/frame_path.cpp`, `src/app/application.cpp`.
- [X] T022 [US3] Scripted switch checks (depends on T019, T021): `RTX_VIEWER_VALIDATION=1 RTX_VIEWER_SWITCH_TEST=10` and `RTX_VIEWER_VIEWPORT_SWITCH_TEST=10` on the 1M sphere with `--frames-in-flight 1` and `2`: no validation messages, `Frame path` line after every switch (CPU while the viewport is on Renoir, GPU back on the RX 6800M), RSS after the tenth within 10 % of the first, final dump identical to the CPU dump. Record in `validation.md`.

---

## Phase 6: User Story 4 — Measurement scope unchanged (Priority: P3)

- [X] T023 [US4] Trace-time scope checks (depends on T021): `RTX_VIEWER_LOG_STATS=1` on the 1M sphere for each backend in the three modes (`cpu`, `gpu` + semaphore + 1 frame, 2 frames), camera still 8 s: averages within 5 % across modes; frame rates recorded; verify by reading the code that no handover work sits between the timestamp / event pair. Record in `validation.md`.

---

## Phase 7: Polish & Cross-Cutting Concerns

- [X] T024 [P] Update `README.md`: the Frame path section of the Stats panel, the three options and environment variables, the self-checks and reasons, frames in flight, the note that the CPU path is the fallback and that the handover is outside the measured time.
- [X] T025 [P] Verify `cmake -DSOURCE_DIR=$PWD -P tests/isolation_check.cmake` passes with `render/frame_path.hpp` and the extended `renderer.hpp` / `viewport.hpp` (fds are ints, no `Vk*` / `hip*`).
- [X] T026 Run `cmake --build --preset debug --target format tidy`, fix every finding in `src/` and `tests/`; build the `release` preset warning-free.
- [X] T027 Final `ctest --preset debug`, the scripted checks of all modes once more after the gates, and the CPU-path regression run (`--frame-path cpu` with the feature 002–004 checks); finalise `specs/005-gpu-frame-path/validation.md`.
- [X] T028 Mark every task done in `specs/005-gpu-frame-path/tasks.md` and add the implementation note to `specs/005-gpu-frame-path/plan.md` Complexity Tracking.

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: T001 first (constitution); T002, T003 in parallel.
- **Foundational (Phase 2)**: T004, T006, T007 in parallel; T005 after T004; T008 after T002; T009 after T006/T008; T010 after T007/T008. Blocks every story.
- **US1 (Phase 3)**: T011 after T009; T012 after T006 (parallel with T011); T013 after T010 (parallel with T011/T012); T014 after T005, T011–T013; T015 after T014; T016 last.
- **US2 (Phase 4)**: T017 any time after T005; T018 after T005; T019 after T015, T017, T018; T020 last.
- **US3 (Phase 5)**: T021 after T015; T022 after T019, T021.
- **US4 (Phase 6)**: T023 after T021.
- **Polish (Phase 7)**: after the desired stories.

### Within Each User Story

- Tests first (T004 before T005); interfaces (T006, T007) before implementations; the controller
  (T014) before the application wiring (T015); scripted validation closes each story.
- Tasks editing the same file are sequential: `src/app/application.cpp` (T015, T019, T021),
  `src/app/frame_path.cpp` (T014, T021), `src/render/hiprt/hiprt_renderer.cpp` (T012 only),
  `src/viewport/vulkan/present_device.cpp` (T008, T013), `src/CMakeLists.txt` (T003 only).

### Parallel Opportunities

- Setup: T002 + T003 after T001.
- Foundational: T004 + T006 + T007 together; T009 + T010 together.
- US1: T011 + T012 + T013 together (three import/export sides).
- US2: T017 + T018 while US1 finishes.
- Polish: T024 + T025 together.

---

## Parallel Example: User Story 1

```text
T009 imported_frame (vk import)  ─┐
T010 shared_frame (vk export)    ─┼─ T011 Vulkan renderers | T012 HIPRT renderer | T013 viewport
                                  └─ T014 FramePathController → T015 application → T016 checks
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Phases 1–2 (constitution, policy, interfaces, export/import blocks).
2. Phase 3: the three sides plus the controller; `--frame-path gpu --frame-sync semaphore`
   dumps equal the CPU dumps for every backend.
3. **STOP and VALIDATE**: frame rate ≥ 3× on the cube; both handovers pass the self-checks.

### Incremental Delivery

- US2 adds the controls, the options and the fallbacks; US3 frames in flight and the switch
  checks; US4 the scope record; Polish closes docs and gates.

### Notes

- The CPU path is never modified: a configuration decided as CPU must behave byte-for-byte like
  feature 004.
- Close every file descriptor exactly once (importer side), including on failure paths.
- Commit after each phase.
