# Research: Vulkan Ray Query Backend and Runtime Backend Switching

No `NEEDS CLARIFICATION` remains. Entries give the decision, the reasoning, and alternatives.

## R1. Ray query from a compute shader

- **Decision**: `shaders/rq_normals/normals.comp`, `local_size 8x8x1`, dispatched with
  `ceil(width/8) x ceil(height/8) x 1`. Each invocation whose `gl_GlobalInvocationID.xy` lies
  inside `extent` builds the same primary ray as `raygen.rgen` (pixel center, `projInverse`,
  `viewInverse`), then:
  `rayQueryInitializeEXT(rq, accelerationStructureEXT(u.tlasAddress), gl_RayFlagsOpaqueEXT, 0xFF,
  origin, 0.0, dir, 1e6); while (rayQueryProceedEXT(rq)) {}` and, if
  `rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionTriangleEXT`,
  reads `rayQueryGetIntersectionInstanceCustomIndexEXT(rq, true)`,
  `rayQueryGetIntersectionPrimitiveIndexEXT(rq, true)` and
  `rayQueryGetIntersectionWorldToObjectEXT(rq, true)` (a `mat4x3`), fetches the three vertex
  positions through the object table exactly like `closest_hit.rchit`, computes
  `normalize(cross(p1 - p0, p2 - p0) * mat3(worldToObject))` and writes
  `vec4(n * 0.5 + 0.5, 1)`; otherwise writes `backgroundColor`. Extensions:
  `GL_EXT_ray_query`, `GL_EXT_buffer_reference`,
  `GL_EXT_shader_explicit_arithmetic_types_int64`.
- **Rationale**: identical ray construction and identical normal math as the RT pipeline
  shaders (FR-002); no culling flags so both faces hit; opaque flag so no any-hit processing.
  `accelerationStructureEXT(uint64_t)` is available with `GL_EXT_ray_query` + buffer device
  address, so the TLAS needs no descriptor here either.
- **Alternatives**: fragment-shader ray query over a fullscreen triangle (needs a render pass and
  an attachment, which the buffer-based frame contract does not want); 16x16 workgroups (no
  measured benefit, 8x8 is the common default for RDNA2).

## R2. Shared GLSL uniform declaration

- **Decision**: move the uniform block and buffer-reference declarations from
  `shaders/rt_normals/rt_common.glsl` to `shaders/common/rt_uniforms.glsl`; it declares only
  `GL_EXT_buffer_reference` and the int64 extension. The three RT pipeline shaders add
  `#extension GL_EXT_ray_tracing : require` and the `RayPayload` struct themselves; the compute
  shader adds `GL_EXT_ray_query`. `rtx_embed_shaders` gets an `INCLUDE_DIRS` argument so both
  shader sets find `shaders/common` (glslc `-I`).
- **Rationale**: one declaration of `RtFrameUniforms` for both backends, so the C++ mirror in
  `frame_targets.hpp` cannot drift from one of them.
- **Alternatives**: duplicate the block in the compute shader (drift risk).

## R3. Shared Vulkan renderer skeleton

- **Decision**: new internal class `vulkan_common::VulkanRendererBase : public Renderer`
  (contracts/vulkan-renderer-base.md). It owns a `VulkanDevice`, `FrameTargets`, `SceneAccel`
  and implements:
  - `addObject` → `SceneAccel::addObject` (unchanged behaviour),
  - `render` → `ensureExtent`, write `RtFrameUniforms`, `resetQueryPool`,
    `bindResources(cmd)` (virtual, binds the backend's pipeline + the shared descriptor set),
    `writeTimestamp2(q0)`, `recordDispatch(cmd, extent)` (virtual), `writeTimestamp2(q1)`,
    barrier, copy to readback, host barrier, submit, wait, read timestamps, invalidate,
    return `RenderResult`.
  Backends implement `name()`, `createPipeline(FrameTargets&)`, `bindResources`,
  `recordDispatch`, and destroy their pipeline before the base destroys the shared objects.
  `VulkanDevice` (also new in `vulkan_common`) encapsulates queue-family choice (graphics +
  compute + timestamps), device creation from a `DeviceSpec {extensions, features chain}`,
  dispatcher init, VMA allocator, command pool, timestamp period / valid-bits mask, and the
  acceleration-structure properties.
- **Rationale**: constitution IV ("same measurement scope for every backend") becomes a
  property of the base class rather than of two copies; III's frame contract is implemented
  once; the RT pipeline backend shrinks to its pipeline + SBT.
- **Alternatives**: copy `vulkan_rt_renderer.cpp` into `vulkan_rq` (two copies of ~300 lines
  that must stay identical; the constitution's "apply to all backends in the same change" rule
  would then rely on discipline alone).

## R4. Ray query backend device requirements and pipeline

- **Decision**: `vulkan_rq::requirements()` = API 1.3 + `AccelerationStructure | RayQuery |
  BufferDeviceAddress | DeferredHostOperations | Synchronization2 | ShaderInt64 | Timestamps`.
  Device extensions: `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`,
  `VK_KHR_deferred_host_operations`; features: `accelerationStructure`, `rayQuery`,
  `bufferDeviceAddress`, `synchronization2`, `shaderInt64`. `RqPipeline`: one descriptor set
  layout (uniform buffer, compute stage), pipeline layout without push constants, compute
  pipeline from the embedded SPIR-V. The dispatch is recorded with `vk::CommandBuffer::dispatch`
  and the output buffer barrier uses `eComputeShader` / `eShaderStorageWrite` as the source
  stage (the base class takes the source stage from the backend: `eRayTracingShaderKHR` for the
  pipeline backend, `eComputeShader` for ray query).
- **Rationale**: mirrors the RT pipeline backend; `DeviceCapabilities::RayQuery` is already
  queried by `vk_device_query.cpp`.
- **Alternatives**: none worth noting.

## R5. Backend registry and startup policy (pure CPU)

- **Decision** (`src/render/backend_registry.hpp`, in `rtx_render_api`, no Vulkan types):
  - `enum class BackendId : std::uint8_t { VulkanRtPipeline, VulkanRayQuery }`.
  - `struct BackendDescriptor { BackendId id; std::string_view name; std::string_view cliId;
    BackendRequirements requirements; }`; `knownBackends()` returns them in the fixed order
    (RT pipeline, ray query). `cliId`s: `vulkan-rt`, `vulkan-rq`.
  - `struct BackendAvailability { BackendDescriptor backend; bool supported; std::string
    reason; }`; `evaluateBackends(const DeviceInfo&)` applies `evaluateDevices` per backend to
    that single device and copies the reason.
  - `struct StartupChoice { BackendId backend; DeviceInfo device; }`;
    `chooseStartupBackend(std::span<const DeviceInfo>, std::optional<BackendId> preferred)`:
    if `preferred` is set and some device is selectable for it, use the first such device;
    otherwise walk `knownBackends()` in order and return the first backend for which
    `pickDefaultDevice(evaluateDevices(devices, req))` succeeds; else `Error{NoCapableDevice}`
    listing every backend's reasons. A `preferred` backend that no device supports is reported
    by the caller (FR-016a) and falls back to the default order.
  - `parseBackendId(std::string_view)` → `std::optional<BackendId>` matching `cliId`
    case-insensitively.
  The `BackendRequirements` of each backend are *declared in the registry* (plain data) and
  each backend's `requirements()` returns the registry's entry: one source of truth, and the
  backend libraries depend on `rtx_render_api` (already the case), never the reverse, so the
  registry stays free of Vulkan code.
- **Rationale**: FR-006/007/014/016a as testable pure functions (constitution VI, VIII).
- **Alternatives**: runtime registration via static initializers (order-dependent, hard to test).

## R6. Switching (application)

- **Decision**: `Application::State` gains `Switching`. `requestSwitch(BackendId)` (from the
  selector) stores `pendingSwitch_` and sets `State::Switching`; the UI draws the
  "Switching to <name>…" overlay and disables the selector and File → Open on that frame.
  At the start of the next `frame()`, `performSwitch()` runs synchronously:
  1. `stats_ = RollingStats{}`; `renderer_.reset()` (the viewport keeps its last frame buffer).
  2. `createRenderer(target, *instance_, deviceId_)`; for each `scene_.objects()`:
     `renderer_->addObject(obj.id, obj.mesh, obj.placement)`.
  3. On any error: message `Failed to switch to <name>: <reason>`, then repeat step 2 with the
     previous backend; if that fails too, message it and enter `NoDevice` (scene kept).
  4. `activeBackend_ = target` (or previous); state → `Idle`. Camera untouched.
  The window stalls during steps 1–3 (spec clarification). `deviceId_` is the device chosen at
  startup and never changes in this feature.
- **Rationale**: simplest correct implementation of FR-010–FR-013; the "overlay first, stall
  next frame" sequence satisfies FR-011.
- **Alternatives**: incremental / threaded rebuild (rejected by the clarification).

## R7. UI selector

- **Decision**: in the Stats panel, above the statistics: `SeparatorText("Backend")`, then one
  `ImGui::RadioButton(name, active)` per `BackendAvailability` in list order; unsupported
  entries are wrapped in `BeginDisabled` and followed by `TextDisabled("(%s)", reason)` on the
  same line (also as a tooltip). Clicking a supported, non-active entry sets
  `UiActions::requestedBackend`. The whole group is disabled while loading or switching.
  Overlay text for switching reuses `centeredText` with the dim rectangle.
- **Rationale**: FR-006–FR-009 with the smallest UI; radio buttons show all options and their
  states at a glance (a combo would hide the disabled reasons).
- **Alternatives**: combo box (hides reasons); menu entries (less discoverable).

## R8. Startup selection for scripted runs

- **Decision**: `main.cpp` parses `--backend <id>` (and `--backend=<id>`); otherwise the
  environment variable `RTX_VIEWER_BACKEND`; remaining arguments are OBJ paths as before.
  Unknown id → `logWarn` + message in the UI + default policy. `--help` prints usage.
- **Rationale**: FR-016a; mirrors the existing `RTX_VIEWER_*` conventions.
- **Alternatives**: config file (out of scope).

## R9. Frame comparison script

- **Decision**: `tests/compare_frames.py A.ppm B.ppm [--tolerance 2] [--max-diff 8]
  [--min-fraction 0.999]`: reads binary P6 PPMs, requires equal sizes, prints the fraction of
  pixels whose every channel differs by ≤ tolerance, the maximum per-channel difference and the
  count of pixels above tolerance; exits 1 when the fraction is below `min-fraction` or the max
  difference exceeds `max-diff`. `--self-test` generates two small synthetic images in memory
  and checks the pass and fail paths; registered in CTest as `compare_frames_selftest` when
  `python3` is found at configure time.
- **Rationale**: FR-016b / SC-001 with no new build dependency.
- **Alternatives**: C++ tool (see Complexity #1).

## R10. Validation of pixel equality on the dev GPU

- **Decision**: expected outcome on RADV: both backends traverse the same acceleration
  structures with the same ray; only shading math order may differ by an ulp, well inside
  2/255. If the first comparison fails on edges (different tie-breaking at triangle borders), the
  per-pixel threshold already allows 0.1% outliers; if more than that differ, tighten the ray
  construction (identical NDC math) before relaxing the spec.
- **Rationale**: keeps the spec's numbers honest; documents what to do if they fail.
