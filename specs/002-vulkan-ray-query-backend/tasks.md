---

description: "Task list for feature 002: Vulkan Ray Query Backend and Runtime Backend Switching"
---

# Tasks: Vulkan Ray Query Backend and Runtime Backend Switching

**Input**: Design documents from `specs/002-vulkan-ray-query-backend/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included. Constitution VIII requires Catch2 tests for CPU logic (backend registry,
startup policy, id parsing); the comparison script's self-test runs in CTest; GPU behaviour is
validated with scripted frame dumps per [quickstart.md](quickstart.md). Write each test task
before the implementation it covers and confirm it fails first.

**Organization**: Tasks are grouped by user story so each story can be implemented and checked on
its own.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: User story the task belongs to (US1, US2, US3)
- Every task names the exact file(s) it touches

## Path Conventions

Single CMake project at the repository root: `src/<module>/`, `shaders/`, `tests/unit/`,
`tests/data/` (see the Project Structure in [plan.md](plan.md)).

## Project-wide rules for every task

- Rules of feature 001 still apply: C++23 with `-Werror`, `std::expected<T, core::Error>`,
  plain `vk::` handles (no `vk::raii` / `vk::Unique*`, move-only owners, reverse-order
  destruction), no Vulkan / GLFW / ImGui types outside `src/render/vulkan_common/`,
  `src/render/vulkan_rt/`, `src/render/vulkan_rq/`, `src/viewport/vulkan/` (ImGui only in
  `src/ui/`), buffer device addresses for every shader buffer, one shared uniform buffer per
  pipeline, RGBA32F buffers end to end.
- Both Vulkan backends share `VulkanRendererBase`; nothing but the backend's dispatch may be
  recorded between the two timestamps (constitution IV).
- After every phase: `cmake --build --preset debug`, `ctest --preset debug`, and the
  `format-check` / `tidy` targets stay clean; `tests/isolation_check.cmake` is part of `ctest`.

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Build-system changes for the new backend, the shared shader include and the script

- [ ] T001 Extend `rtx_embed_shaders` in `cmake/EmbedSpirv.cmake` with an optional `INCLUDE_DIRS <dirs...>` argument: every directory is passed to glslc as `-I <dir>` in addition to the shader's own directory (keep the depfile so included files trigger rebuilds).
- [ ] T002 [P] Create `shaders/common/rt_uniforms.glsl` by moving the `RtFrameUniforms` block, the `OutputTexels` / `Positions` / `Indices` / `ObjectTable` buffer references and `ObjectGeometry` from `shaders/rt_normals/rt_common.glsl`; it declares only `GL_EXT_buffer_reference` and `GL_EXT_shader_explicit_arithmetic_types_int64`. Delete `shaders/rt_normals/rt_common.glsl`.
- [ ] T003 [P] Update `shaders/rt_normals/raygen.rgen`, `shaders/rt_normals/miss.rmiss`, `shaders/rt_normals/closest_hit.rchit` (depends on T002): each adds `#extension GL_EXT_ray_tracing : require`, declares `struct RayPayload { vec4 color; }` (put it in a tiny `shaders/rt_normals/rt_payload.glsl` included by all three) and includes `rt_uniforms.glsl`; shader bodies unchanged.
- [ ] T004 [P] Add `tests/compare_frames.py` per [contracts/compare-frames.md](contracts/compare-frames.md): P6 PPM reader (comment lines allowed), `--tolerance` (default 2), `--max-diff` (default 8), `--min-fraction` (default 0.999), prints `size`, `within_tolerance`, `max_channel_diff`, `outliers`, `result`; exit 0 PASS / 1 FAIL / 2 usage or size mismatch; `--self-test` builds two 64x64 images (3 pixels at +5, one at +20, plus a 32x32 for the mismatch) and checks FAIL with defaults, PASS with `--max-diff 20`, and the size-mismatch error. Standard library only.
- [ ] T005 Register the self-test in `tests/CMakeLists.txt` (depends on T004): `find_program(Python3_EXECUTABLE NAMES python3)`; when found, `add_test(NAME compare_frames_selftest COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/compare_frames.py" --self-test)`; when not found, `message(STATUS "python3 not found: compare_frames_selftest skipped")`.
- [ ] T006 Update `src/CMakeLists.txt`: add the new sources to `rtx_vulkan_common` (`render/vulkan_common/vulkan_device.cpp`, `render/vulkan_common/scene_accel.cpp`, `render/vulkan_common/frame_targets.cpp`, `render/vulkan_common/vulkan_renderer_base.cpp`), remove `acceleration_structures.cpp` and `frame_targets.cpp` from `rtx_vulkan_rt`, pass `INCLUDE_DIRS "${RTX_SHADER_DIR}/common"` to both `rtx_embed_shaders` calls, add `render/backend_registry.cpp` to `rtx_render_api`, add a new library `rtx_vulkan_rq` (`render/vulkan_rq/vulkan_rq_renderer.cpp`, `render/vulkan_rq/rq_pipeline.cpp`, embedded `shaders/rq_normals/normals.comp` with the same include dir, links `rtx_vulkan_common rtx_scene`, `rtx_set_warnings`), add `app/backends.cpp` to the executable and link `rtx_vulkan_rq`.

**Checkpoint**: the build configures; it will not link until Phase 2 provides the moved files.

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Shared Vulkan renderer skeleton (refactor of the RT pipeline backend) and the pure
backend registry; everything the two user stories build on.

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [ ] T007 [P] Write `tests/unit/backend_registry_tests.cpp` per [contracts/backend-registry.md](contracts/backend-registry.md): list order and names (`"Vulkan RT pipeline"`, `"Vulkan ray query"`; cliIds `vulkan-rt`, `vulkan-rq`); `backendDescriptor(id).id == id`; `evaluateBackends` on a dual-capable discrete device → both supported with empty reasons; device without `RayQuery` → ray query unsupported, reason contains `VK_KHR_ray_query`; device without `RayTracingPipeline` → RT pipeline unsupported; integrated device → both unsupported with `Integrated GPU`; `chooseStartupBackend`: default order picks `VulkanRtPipeline` on a dual-capable dGPU; picks `VulkanRayQuery` when the only dGPU lacks the RT pipeline; `preferred = VulkanRayQuery` honoured; preferred backend unsupported → default order; no capable device → `NoCapableDevice` whose message names both backends; `parseBackendId("vulkan-rt")`, `parseBackendId("VULKAN-RQ")`, unknown → nullopt. Add the file to `rtx_unit_tests` in `tests/CMakeLists.txt`.
- [ ] T008 Implement `src/render/backend_registry.hpp` and `src/render/backend_registry.cpp` exactly per the contract (depends on T007): `enum class BackendId : std::uint8_t { VulkanRtPipeline, VulkanRayQuery }`; `BackendDescriptor { BackendId id; std::string_view name; std::string_view cliId; BackendRequirements requirements; }` with the RT pipeline requirements of feature 001 and the ray query requirements (API 1.3, `AccelerationStructure | RayQuery | BufferDeviceAddress | DeferredHostOperations | Synchronization2 | ShaderInt64 | Timestamps`); `knownBackends()`, `backendDescriptor()`, `evaluateBackends()` (via `evaluateDevices` on a one-element span), `chooseStartupBackend()` (preferred first, then list order; error lists every backend's device reasons), `parseBackendId()` (case-insensitive). No Vulkan includes. Pass T007.
- [ ] T009 Create `src/render/vulkan_common/vulkan_device.hpp` and `src/render/vulkan_common/vulkan_device.cpp` per [contracts/vulkan-renderer-base.md](contracts/vulkan-renderer-base.md): move-only `VulkanDevice` with `DeviceSpec { std::vector<const char*> extensions; std::function<void(...)> enableFeatures; }`; `create(const VulkanInstance&, std::uint32_t deviceId, const DeviceSpec&)` chooses the first graphics+compute queue family with `timestampValidBits > 0`, builds the feature chain (`Features2` → `Vulkan12Features` → `Vulkan13Features` → backend chain tail), creates the device, initializes a per-device `Dispatch`, the queue, the VMA allocator (BDA flag), a resettable command pool, reads `timestampPeriod`, the timestamp mask, `PhysicalDeviceAccelerationStructurePropertiesKHR` and `PhysicalDeviceRayTracingPipelinePropertiesKHR` (zero when the extension is absent); `destroy()` in reverse order. Extracted from `vulkan_rt_renderer.cpp`.
- [ ] T010 [P] Move `src/render/vulkan_rt/acceleration_structures.hpp/.cpp` to `src/render/vulkan_common/scene_accel.hpp/.cpp` (namespace `rtx::render::vulkan_common`, class `SceneAccel`, `ObjectGeometry` unchanged) and `src/render/vulkan_rt/frame_targets.hpp/.cpp` to `src/render/vulkan_common/frame_targets.hpp/.cpp` (`RtFrameUniforms` with its static_asserts unchanged); update includes in `src/render/vulkan_rt/rt_pipeline.cpp`.
- [ ] T011 Create `src/render/vulkan_common/vulkan_renderer_base.hpp` and `src/render/vulkan_common/vulkan_renderer_base.cpp` (depends on T009, T010): `class VulkanRendererBase : public Renderer` with `device()`, `addObject()`, `render()` final; protected `initBase(instance, deviceId, requirements, spec)` (queries `DeviceInfo`, checks `evaluateDevices` selectable → else `NoCapableDevice`, creates `VulkanDevice`, `FrameTargets`, `SceneAccel` with the AS scratch alignment, then calls `createPipeline()`), `shutdownBase()` (wait idle, `destroyPipeline()`, accel, targets, device), pure virtual `createPipeline()`, `destroyPipeline()`, `bindResources(vk::CommandBuffer)`, `recordDispatch(vk::CommandBuffer, Extent2D)`, `dispatchStage()`; `render()` records exactly: `ensureExtent`, uniforms write + flush, `begin`, `resetQueryPool`, `bindResources`, `writeTimestamp2(eAllCommands, 0)`, `recordDispatch`, `writeTimestamp2(eAllCommands, 1)`, barrier `dispatchStage()`/`eShaderStorageWrite` → `eCopy`/`eTransferRead`, `copyBuffer`, host barrier, `end`, submit + fence wait, 64-bit query read, `gpuTimeMs`, invalidate, `RenderResult`. Moved from `vulkan_rt_renderer.cpp`.
- [ ] T012 Rewrite `src/render/vulkan_rt/vulkan_rt_renderer.cpp` as `VulkanRtRenderer : VulkanRendererBase` (depends on T011): `requirements()` returns `backendDescriptor(BackendId::VulkanRtPipeline).requirements`; `DeviceSpec` with the three RT extensions and the AS + RT pipeline feature structs; `createPipeline()` builds `RtPipeline` from `targets().uniforms()` and the device's RT pipeline properties; `bindResources` binds the RT pipeline + descriptor set; `recordDispatch` = `traceRaysKHR(regions, w, h, 1)`; `dispatchStage()` = `eRayTracingShaderKHR`; public header unchanged. Build, run `ctest`, and re-dump `tests/data/cube.obj` (`RTX_VIEWER_DUMP_FRAME`) to confirm the frame is identical to the feature 001 dump (compare with `tests/compare_frames.py`, expect `max_channel_diff: 0`).

**Checkpoint**: feature 001 behaviour unchanged (same cube dump, validation layer silent); registry tests pass.

---

## Phase 3: User Story 1 - Render with the ray query backend (Priority: P1) 🎯 MVP

**Goal**: A second backend, selectable at startup (`--backend vulkan-rq`), that renders the same
normals image through the same frame path and the same timing scope.

**Independent Test**: `--backend vulkan-rq tests/data/cube.obj` shows the cube with the same
face colors as `--backend vulkan-rt`; `tests/compare_frames.py` on the two dumps reports PASS
(quickstart "Scripted image comparison", scenarios 2 and 8).

### Implementation for User Story 1

- [ ] T013 [P] [US1] Create `shaders/rq_normals/normals.comp` per research R1: `#version 460`, `GL_EXT_ray_query`, include `rt_uniforms.glsl`, `layout(local_size_x = 8, local_size_y = 8, local_size_z = 1)`; return when `gl_GlobalInvocationID.xy` is outside `u.extent`; build the primary ray exactly as `raygen.rgen` (pixel center, `projInverse`, `viewInverse`, normalized direction); `rayQueryInitializeEXT(rq, accelerationStructureEXT(u.tlasAddress), gl_RayFlagsOpaqueEXT, 0xFF, origin, 0.0, dir, 1.0e6)`; `while (rayQueryProceedEXT(rq)) {}`; on a committed triangle: read instance custom index, primitive index and `rayQueryGetIntersectionWorldToObjectEXT(rq, true)`, fetch the three positions through `ObjectTable` / `Indices` / `Positions`, `n = normalize(cross(p1 - p0, p2 - p0) * mat3(worldToObject))`, write `vec4(n * 0.5 + 0.5, 1.0)`; otherwise write `u.backgroundColor`; output index `y * u.extent.x + x`. Verify with `glslc --target-env=vulkan1.3 -I shaders/common`.
- [ ] T014 [P] [US1] Create `src/render/vulkan_rq/rq_pipeline.hpp` and `src/render/vulkan_rq/rq_pipeline.cpp`: move-only `RqPipeline` with `create(Context{device, dispatch, allocator}, vk::Buffer uniformBuffer, vk::DeviceSize uniformSize)`: descriptor set layout `{0, eUniformBuffer, 1, eCompute}`, pool + set written to the uniform buffer, pipeline layout without push constants, shader module from `shaders::normals_comp_spv`, `vk::ComputePipelineCreateInfo`; accessors `pipeline()`, `layout()`, `descriptorSet()`; `destroy()` in reverse order.
- [ ] T015 [US1] Create `src/render/vulkan_rq/vulkan_rq_renderer.hpp` (public: `requirements()`, `createVulkanRqRenderer(const VulkanInstance&, std::uint32_t deviceId)`, no Vk types) and `src/render/vulkan_rq/vulkan_rq_renderer.cpp` (depends on T011, T014): `VulkanRqRenderer : VulkanRendererBase`, `name()` = `"Vulkan ray query"`, `requirements()` = `backendDescriptor(BackendId::VulkanRayQuery).requirements`; `DeviceSpec` extensions `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `VK_KHR_deferred_host_operations` and features `accelerationStructure`, `rayQuery` (+ the base's `bufferDeviceAddress`, `synchronization2`, `shaderInt64`); `createPipeline()` builds `RqPipeline`; `bindResources` binds the compute pipeline + set; `recordDispatch` = `dispatch((w + 7) / 8, (h + 7) / 8, 1)`; `dispatchStage()` = `eComputeShader`.
- [ ] T016 [US1] Create `src/app/backends.hpp` and `src/app/backends.cpp`: `std::expected<std::unique_ptr<render::Renderer>, core::Error> createRenderer(render::BackendId, const render::vulkan_common::VulkanInstance&, std::uint32_t deviceId)` switching to `vulkan_rt::createVulkanRtRenderer` / `vulkan_rq::createVulkanRqRenderer`.
- [ ] T017 [US1] Extend `src/app/main.cpp`: parse `--backend <id>` and `--backend=<id>` (and `--help` printing `rtx-viewer [--backend vulkan-rt|vulkan-rq] [model.obj ...]`), else `RTX_VIEWER_BACKEND`; pass `std::optional<std::string> requestedBackend` plus the OBJ paths to `Application::run`.
- [ ] T018 [US1] Extend `src/app/application.hpp` and `src/app/application.cpp` (depends on T008, T016, T017): `run(objPaths, requestedBackend)`; in `initialize()` replace the single-backend device pick with `parseBackendId` (unknown → `logWarn` + message `Unknown backend '<text>' (use vulkan-rt or vulkan-rq)`) and `chooseStartupBackend(devices, preferred)`; when the preferred backend was requested but the choice differs, add the message `Backend '<name>' is not supported by <GPU>: <reason>; using <default>`; store `deviceId_`, `activeBackend_` and `backends_ = evaluateBackends(choice.device)`; create the renderer through `createRenderer`; on `NoCapableDevice` keep the existing `NoDevice` path with `backends_` evaluated against the first discrete device (or empty).
- [ ] T019 [US1] Run the scripted comparison from [quickstart.md](quickstart.md) for `tests/data/cube.obj` and for a ~1M-triangle model with both backends; record `within_tolerance` / `max_channel_diff` in `specs/002-vulkan-ray-query-backend/validation.md` (create the file with the automated-gates table and scenario table of feature 001's validation record). If the comparison fails, fix the ray construction in `shaders/rq_normals/normals.comp` before touching the spec thresholds (research R10).

**Checkpoint**: both backends render the cube and the 1M model identically within tolerance; validation layer silent for `--backend vulkan-rq`.

---

## Phase 4: User Story 2 - Switch backends at runtime (Priority: P2)

**Goal**: A backend selector in the Stats panel and a blocking switch that keeps scene, camera
and object count, restores the previous backend on failure.

**Independent Test**: load a model, move the camera, click the other backend: overlay, brief
stall, same view with the new backend; 10 switches in a row without a message (quickstart
scenarios 1, 3, 4, 5, 7, 10).

### Implementation for User Story 2

- [ ] T020 [P] [US2] Extend `src/ui/main_window.hpp`: `UiState` gains `std::span<const render::BackendAvailability> backends`, `std::optional<render::BackendId> activeBackend`, `std::optional<std::string> switchingToName`; `UiActions` gains `std::optional<render::BackendId> requestedBackend`. No ImGui types in the header.
- [ ] T021 [US2] Extend `src/ui/main_window.cpp` (depends on T020) per [contracts/ui.md](contracts/ui.md): in `drawStatsPanel` replace the `Backend: <name>` line with `SeparatorText("Backend")` and one `ImGui::RadioButton(name, active)` per entry in list order; unsupported entries inside `BeginDisabled`/`EndDisabled` followed by `SameLine(); TextDisabled("(%s)", reason)` and a tooltip with the reason; the whole group disabled while `loadingFileName` or `switchingToName` is set or `activeBackend` is empty; clicking a supported non-active entry sets `requestedBackend`. In `drawViewportPanel` draw the dim rectangle + centered `Switching to <name>…` when `switchingToName` is set, and treat it like loading for camera input (ignored) and `openEnabled`.
- [ ] T022 [US2] Extend `src/app/application.hpp` and `src/app/application.cpp` (depends on T018, T021): `State::Switching`, `std::optional<render::BackendId> pendingSwitch_`; in `frame()`: if `state_ == Switching && pendingSwitch_` at the start of the frame (i.e. the overlay frame was presented) call `performSwitch()`; `uiState()` fills `backends`, `activeBackend`, `switchingToName` and sets `openEnabled = false` while Switching; after `draw()`, if `actions.requestedBackend` is set, `state_ == Idle` and it differs from `activeBackend_`, set `pendingSwitch_` and `state_ = Switching` (same backend → ignore). `performSwitch()` per research R6: `stats_ = RollingStats{}`, `renderer_.reset()`, `createRenderer(target)` + `addObject` for every `scene_.objects()` (`id`, `mesh`, `placement`); on failure add `Failed to switch to <name>: <reason>` and rebuild the previous backend the same way; if that fails add `Failed to restore <name>: <reason>` and enter `NoDevice`; on success set `activeBackend_`; camera untouched; state → `Idle` (or `NoDevice`); `pendingSwitch_.reset()`. Camera input and rendering are skipped while Switching (as for Loading).
- [ ] T023 [US2] Run quickstart scenarios 3, 4, 5, 7 and 10 (switch with a loaded 1M model, same-backend click, 10 switches with timing and `ps -o rss` before/after for SC-003, selector disabled during load, resize during a switch) with the validation layer on; record results in `specs/002-vulkan-ray-query-backend/validation.md` and fix any validation message or stale state found (e.g. destruction order when a renderer is replaced).

**Checkpoint**: switching works both ways on the dev GPU with no validation messages.

---

## Phase 5: User Story 3 - Compare render times between backends (Priority: P3)

**Goal**: Trace time and FPS attributed to the active backend only, reset on every switch, same
label and units for both.

**Independent Test**: after a switch the Stats values show `—` until the first frame, then only
the new backend's average; both backends' readings are stable within ±10% (quickstart
scenario 6).

### Implementation for User Story 3

- [ ] T024 [US3] Verify in `src/app/application.cpp` that `performSwitch()` constructs a fresh `RollingStats` before the first frame of the new backend and that no `addGpuSample` / `addFrameTick` is called while Switching; add a `core::logInfo("Backend switched to {} ({} objects re-added)", name, count)` line for scripted checks.
- [ ] T025 [US3] Verify `src/ui/main_window.cpp` shows `GPU trace time (avg 0.5 s): —` / `FPS: —` right after a switch (snapshot invalid) and the same label text for both backends; the backend name appears only in the radio group (no duplicate `Backend:` line).
- [ ] T026 [US3] Run quickstart scenario 6 (10 readings per backend with the camera still on the 1M model) and record both medians and spreads in `specs/002-vulkan-ray-query-backend/validation.md` (SC-004).

**Checkpoint**: all three user stories validated on the dev GPU.

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: Documentation, gates, constitution bookkeeping

- [ ] T027 [P] Update `README.md`: `--backend vulkan-rt|vulkan-rq` and `RTX_VIEWER_BACKEND` in the run section, the backend selector in Controls, and the scripted comparison commands.
- [ ] T028 [P] Update `tests/isolation_check.cmake`: add `src/render/vulkan_rq/vulkan_rq_renderer.hpp` and `src/render/backend_registry.hpp` to the shared-header list (they must stay free of Vulkan types).
- [ ] T029 Run `cmake --build --preset debug --target format tidy`, fix every finding in `src/`, `tests/`, `shaders/`; build the `release` preset warning-free.
- [ ] T030 Run the full `ctest --preset debug` and the `--backend vulkan-rt` / `--backend vulkan-rq` dumps with `RTX_VIEWER_VALIDATION=1` once more after the gates; update `specs/002-vulkan-ray-query-backend/validation.md` with the final automated-gates table.
- [ ] T031 Mark every task done in `specs/002-vulkan-ray-query-backend/tasks.md` and add a note to `specs/002-vulkan-ray-query-backend/plan.md` Complexity Tracking stating that no constitution deviation was needed (the shared Vulkan helpers live under `render/vulkan_common` per v1.2.1).

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: T002 → T003; T004 → T005; T006 last (it references the files created in Phase 2, so configure only after T009–T012 exist, or create them first).
- **Foundational (Phase 2)**: T007 → T008; T009 and T010 independent; T011 needs T009, T010; T012 needs T011. Blocks every user story.
- **US1 (Phase 3)**: needs Phase 2; T013 and T014 in parallel; T015 needs T011, T014; T016 needs T015; T017 independent; T018 needs T008, T016, T017; T019 last.
- **US2 (Phase 4)**: needs US1 (`createRenderer`, `activeBackend_`, `backends_`); T020 → T021 → T022 → T023.
- **US3 (Phase 5)**: needs US2's `performSwitch()`; T024–T026.
- **Polish (Phase 6)**: after the desired stories.

### Within Each User Story

- Tests first where they exist (T007 before T008); shaders and pipelines before the renderer; renderer before the app; app before UI wiring; scripted validation last.
- Tasks editing the same file are sequential: `src/app/application.cpp` (T018, T022, T024), `src/ui/main_window.cpp` (T021, T025), `src/CMakeLists.txt` (T006 only), `tests/CMakeLists.txt` (T005, T007).

### Parallel Opportunities

- Setup: T002, T004 together; T003 after T002.
- Foundational: T007, T009, T010 together.
- US1: T013, T014, T017 together after Phase 2.
- Polish: T027, T028 together.

---

## Parallel Example: User Story 1

```bash
# After Phase 2, launch together:
Task: "Create shaders/rq_normals/normals.comp"
Task: "Create src/render/vulkan_rq/rq_pipeline.hpp/.cpp"
Task: "Extend src/app/main.cpp with --backend parsing"
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Phase 1 + Phase 2 (refactor; feature 001 must still produce an identical cube dump).
2. Phase 3: ray query backend selectable with `--backend vulkan-rq`.
3. **Stop and validate**: `compare_frames.py` PASS on cube and 1M model.

### Incremental Delivery

1. US1 → scripted comparison proves the second backend.
2. US2 → runtime switching in the UI.
3. US3 → stats attribution verified.
4. Polish → docs, gates, validation record.

---

## Notes

- 31 tasks: Setup 6, Foundational 6, US1 7, US2 4, US3 3, Polish 5.
- [P] = different files and no dependency on an unfinished task.
- Commit after each phase; the Phase 2 checkpoint (identical cube dump) is the safety net for the refactor.
