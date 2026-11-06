# Research: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

All Technical Context items are resolved; no `NEEDS CLARIFICATION` remains. Each entry lists the
decision, why, and what else was considered.

## R1. Build system and toolchain

- **Decision**: One top-level CMake project (`cmake_minimum_required(VERSION 3.28)`),
  `CMakePresets.json` with `debug` and `release` presets using Ninja, `CMAKE_CXX_STANDARD 23`
  with extensions off. Project targets get `-Wall -Wextra -Wpedantic -Wconversion -Wshadow
  -Werror` via `cmake/Warnings.cmake`. Submodule targets are added with `SYSTEM` and `-w`.
  `CMAKE_EXPORT_COMPILE_COMMANDS ON` for clang-tidy.
- **Rationale**: matches constitution I and VII; presets give one command to configure.
- **Alternatives**: plain `cmake -G Ninja` without presets (more typing, easy to forget flags).
- **Environment note**: dev machine has GCC 15.2, CMake 4.2.3, Ninja 1.13.2, Vulkan SDK
  1.4.363.1 (`$VULKAN_SDK`), `glslc` from shaderc. `clang-format` and `clang-tidy` are **not
  installed** and must be installed before the merge gate can be checked (see quickstart).

## R2. Dependencies (submodules) used by this feature

- **Decision**: add glm, imgui (`docking` branch), glfw (3.4), VulkanMemoryAllocator, rapidobj,
  nativefiledialog-extended, Catch2 (v3). Do not add ImGuizmo or HIPRT yet.
- **Rationale**: only what this feature needs; both deferred submodules are approved and arrive
  with the editing and HIPRT features.
- **Alternatives**: add all approved submodules now (unused code, longer clone, no benefit).

## R3. Vulkan API usage and error handling

- **Decision**: plain Vulkan-Hpp `vk::` handles (`vk::Instance`, `vk::Device`, `vk::Buffer`, …)
  from the SDK headers — **no `vk::raii` and no `vk::Unique*` handles** (project owner's choice).
  Compiled with `VULKAN_HPP_NO_EXCEPTIONS`, `VULKAN_HPP_NO_SMART_HANDLE`, and
  `VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1` (`VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE` in
  `vulkan_common`; the default dispatcher is initialized once with the instance and again with
  each device). With exceptions off, calls return `vk::Result` or `vk::ResultValue<T>`; helpers
  in `vk_internal.hpp` (`check(vk::Result)`, `unwrap(vk::ResultValue<T>)`) turn them into
  `std::expected<T, Error>` (`ErrorCode::Vulkan`, message includes the call and
  `vk::to_string(result)`). `VK_ERROR_DEVICE_LOST` and out-of-memory results are logged and abort
  the process. Target API version 1.3 (sync2, buffer device address and dynamic rendering are
  core).
- **Ownership rule**: every Vulkan object is owned by exactly one project class that is
  move-only (copy deleted, move leaves the source with null handles) and destroys its handles in
  its destructor in reverse creation order, after `device.waitIdle()` where the GPU may still use
  them. Partially constructed objects are cleaned up by the same destructor (handles start as
  `nullptr`; destroying a null handle is a no-op). VMA allocations follow the same rule
  (`vmaDestroyBuffer` / `vmaDestroyImage`). Order inside a backend: pipeline/SBT → descriptor
  objects → acceleration structures → buffers/images → query pool → command pool → VMA allocator
  → device. `VulkanInstance` is destroyed last, after the Viewport and every renderer.
- **Rationale**: constitution I requires `std::expected` for recoverable errors; plain handles
  keep destruction explicit and visible, which matters when a renderer is destroyed and
  re-created at runtime (constitution II).
- **Alternatives**: `vk::raii` (rejected by the project owner); `vk::Unique*` smart handles (same
  reason); C API (more verbose than Vulkan-Hpp, no type-safe enums/flags); Vulkan-Hpp with
  exceptions (conflicts with constitution I).

## R4. One instance, two devices

- **Decision**: `VulkanInstance` (in `render/vulkan_common`) creates the single `vk::Instance`
  with `VK_KHR_surface` + the platform surface extensions GLFW reports
  (`glfwGetRequiredInstanceExtensions`), plus validation layers in debug builds when present.
  It also enumerates physical devices into plain `DeviceInfo` structs. The Renderer creates its own
  `VkDevice` on the selected device with one graphics+compute queue. The Viewport creates its own
  `VkDevice` on the renderer's physical device if it can present to the surface; otherwise on the
  first device that can (on hybrid laptops that may be the integrated GPU, which is allowed for
  presentation — device policy only restricts the renderer).
- **Rationale**: constitution III; the public `vulkan_instance.hpp` is opaque (pimpl), so the app
  can hold it without seeing Vk types.
- **Alternatives**: Viewport owns the instance (forces Vk types through the app layer); separate
  instances (forbidden).

## R5. Device selection policy (automatic in this feature)

- **Decision**: `evaluateDevices(std::span<const DeviceInfo>, const BackendRequirements&)` returns
  a `DeviceCandidate` per device with `selectable` and `reason`. Not selectable when type is not
  `Discrete` ("integrated GPU", "CPU / software device", …) or when a required capability is
  missing (reason names it). `pickDefaultDevice` returns the first selectable candidate or an
  `Error{NoCapableDevice}` carrying all reasons. Requirements for this backend: API ≥ 1.3,
  `VK_KHR_acceleration_structure`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_deferred_host_operations`,
  features `accelerationStructure`, `rayTracingPipeline`, `bufferDeviceAddress`,
  `synchronization2`, `shaderInt64`, and a queue with `timestampValidBits > 0`. The Viewport's
  presentation device needs `bufferDeviceAddress`, `shaderInt64`, and `dynamicRendering`.
- **Rationale**: constitution VI requires pure, testable filtering; the same function will feed
  the future device selector UI. On the dev machine this picks the RX 6800M and rejects the Renoir
  iGPU and llvmpipe.
- **Alternatives**: pick "best" device by VRAM (unneeded policy, harder to explain).

## R6. Ray tracing renderer design

- **Decision**:
  - Per object: vertex buffer (tightly packed `vec3` positions as loaded) and `uint32` index
    buffer, uploaded once via staging; one BLAS (opaque triangles, `PREFER_FAST_TRACE`, no
    compaction in this feature).
  - TLAS rebuilt from scratch whenever an object is added; instance transform = the object's
    placement matrix (3×4 row-major), `instanceCustomIndex` = object slot,
    `TRIANGLE_FACING_CULL_DISABLE` set. An empty scene builds a TLAS with zero instances so the
    render path is identical (every ray misses).
  - **Output**: a plain device-local GPU buffer of `width × height` RGBA32F texels (`vec4`, 16 B
    per pixel, row-major, top row first) — no `VkImage`. Raygen writes
    `output.texels[y * width + x]`.
  - **Buffer access rule (all Vulkan shaders)**: every buffer a shader reads or writes is reached
    through a buffer device address (`GL_EXT_buffer_reference`, scalar layout). The only
    descriptor-bound resource is one uniform buffer; there are no storage-buffer or
    storage-image descriptors.
  - **One shared uniform buffer for raygen, closest hit, and miss** (`RtFrameUniforms`, std140,
    descriptor set 0 binding 0, visible to all three stages, host-visible, rewritten before each
    `render` submission; the render is synchronous, so one copy suffices):
    `viewInverse`, `projInverse` (mat4), `tlasAddress`, `outputAddress`, `objectsAddress`
    (`uint64_t`), `extent` (uvec2), `backgroundColor` (vec4). The TLAS is used through
    `accelerationStructureEXT(tlasAddress)`, so it needs no descriptor either. `objectsAddress`
    points to an array of `ObjectGeometry {uint64 vertexAddress; uint64 indexAddress;}` indexed by
    `gl_InstanceCustomIndexEXT`. No push constants.
  - Shaders (GLSL, `GL_EXT_ray_tracing`, `GL_EXT_buffer_reference`,
    `GL_EXT_shader_explicit_arithmetic_types_int64`, scalar layout; the uniform block is declared
    once in a shared include `rt_common.glsl`): raygen builds the ray from the inverse matrices,
    `traceRayEXT` with `gl_RayFlagsOpaqueEXT` and no culling flags, then writes the payload to the
    output buffer; closest hit fetches the three positions, computes `cross(p1 - p0, p2 - p0)` in
    object space, transforms with `normalize(n * mat3(gl_WorldToObjectEXT))`, no flip; payload
    color = `n * 0.5 + 0.5`, alpha 1. Miss returns `backgroundColor` = `(0.1, 0.1, 0.1, 1.0)`.
  - SBT: raygen, miss, one hit group; regions aligned to `shaderGroupBaseAlignment`.
  - Extra device requirement: `shaderInt64` (for 64-bit addresses in the uniform block).
- **Rationale**: flat normals and no back-face handling follow the spec clarifications; computing
  the normal from positions avoids storing per-face normals and keeps vertex data unmodified.
  Buffer device addresses plus a single shared uniform buffer (project owner's choice) give one
  descriptor layout for the whole pipeline, and a plain output buffer makes the frame a flat
  array that maps 1:1 onto the CPU span and the Viewport's buffer.
  Background 0.1 gray maps back to a vector of length ≈1.39, so no unit normal can produce it
  (FR-014).
- **Alternatives**: precomputed per-triangle normal buffer (more memory, extra upload; may be
  revisited for performance); TLAS update instead of rebuild (only matters with editing);
  RGBA32F storage image + descriptors (replaced by the buffer design); push constants for the
  camera (replaced by the shared uniform buffer).

## R7. GPU timing

- **Decision**: a 2-entry timestamp query pool per frame. Command buffer: reset queries →
  `writeTimestamp2(ALL_COMMANDS, q0)` → `traceRaysKHR` → `writeTimestamp2(ALL_COMMANDS, q1)` →
  buffer barrier (ray tracing shader write → transfer read) → `copyBuffer` from the output buffer
  to the readback buffer. The uniform buffer is written on the host before submission (covered
  by the submit's implicit host-write visibility).
  After the fence, `getQueryPoolResults(…, WAIT | 64_BIT)`; time = `(q1 - q0) *
  timestampPeriod / 1e6` ms, masked by `timestampValidBits`.
- **Rationale**: constitution IV — only the trace dispatch is inside the timestamps; the copy and
  AS builds (separate one-time submissions) are outside.
- **Alternatives**: `TOP_OF_PIPE`/`BOTTOM_OF_PIPE` (deprecated in sync2 semantics, can include
  earlier work); CPU timers (forbidden).

## R8. Frame transfer, viewport, and presentation surface

- **Decision**:
  - Renderer readback buffer: VMA `AUTO_PREFER_HOST` + `HOST_ACCESS_RANDOM`, persistently mapped;
    `FrameView` exposes it as `std::span<const glm::vec4>` valid until the next `render` call.
  - Viewport receives the frame into **buffers, not images**: per frame in flight, a
    host-visible staging buffer and a device-local RGBA32F frame buffer (`vec4` per pixel,
    `SHADER_DEVICE_ADDRESS` usage), both resized when the extent changes. `uploadFrame` does one
    `memcpy` into staging and records `copyBuffer` staging → frame buffer + a buffer barrier
    (transfer write → fragment shader read) before the ImGui pass.
  - The Viewport has **its own uniform buffer** (`ViewportUniforms`, one per frame in flight,
    descriptor set 0 binding 0): `frameAddress` (`uint64_t`), `frameExtent` (uvec2),
    `panelOrigin` (ivec2, framebuffer pixels), `srgbCompensate` (uint). It is not shared with the
    renderer's uniform buffer.
  - Drawing: inside the Viewport panel, `drawFrame()` reserves the panel content area and adds an
    ImGui draw callback. In the callback the Viewport binds its own `present_frame` pipeline
    (fullscreen triangle vertex shader + fragment shader, built for the swapchain format with
    dynamic rendering), sets viewport/scissor to the panel rect, draws, then requests
    `ImDrawCallback_ResetRenderState`. The fragment shader computes the pixel from
    `gl_FragCoord.xy - panelOrigin`, reads `frame.texels[y * width + x]` through the buffer
    address, and outputs it — no texture, no sampler, no filtering (1:1 pixels).
  - Swapchain format: among the formats the surface reports, prefer `B8G8R8A8_UNORM`,
    `R8G8B8A8_UNORM`, `A2B10G10R10_UNORM_PACK32`; otherwise take the first reported format. If the
    chosen format is `*_SRGB`, `srgbCompensate = 1` and the fragment shader applies the
    sRGB→linear curve before output, so the hardware encode restores the original values
    (0.5 → ~128). Present mode FIFO.
  - ImGui's own UI rendering (fonts, widgets) keeps using `imgui_impl_vulkan` unchanged; the
    buffer-address rule applies to project shaders.
- **Rationale**: constitution III (RGBA32F end-to-end, conversion only at presentation, any
  surface format, sRGB compensated) with the project owner's choice of buffers instead of images
  on both sides. The conversion now lives in a single fragment shader; no extra compute pass or
  second image.
- **Known cost**: RGBA32F readback is 16 B/pixel (~33 MB per 1080p frame), which will cap FPS;
  accepted by design (no performance target in this feature).
- **Alternatives**: RGBA8 transfer (violates the constitution); GPU interop (deferred by III);
  RGBA32F `VkImage` + `ImGui::Image` with a sampler (replaced by the buffer design; also avoided
  the lack of guaranteed linear filtering for 32-bit float images).

## R9. OBJ loading

- **Decision**: `ObjMeshLoader` uses `rapidobj::ParseFile(path, rapidobj::MaterialLibrary::Ignore())`,
  then `rapidobj::Triangulate`. All shapes are merged into one `Mesh`: positions copied verbatim
  from `attributes.positions`, indices from each face's `position_index`; normals and UVs are
  ignored. Errors (file missing, parse error, index out of range reported by rapidobj, zero
  triangles, zero extent on all axes) become `Error` with the file name and a readable reason.
- **Rationale**: rapidobj is approved, fast (multithreaded), and handles polygon triangulation and
  material skipping; using position indices only keeps vertex data unmodified (constitution V).
- **Alternatives**: own parser (more tests, slower); tinyobjloader (not approved).

## R10. Background loading with frozen view

- **Decision**: `app/model_loading` opens the NFD dialog on the main thread (blocking, modal),
  then parses on a `std::jthread`; the main loop enters `Loading` state: keeps polling events
  and drawing ImGui (≥10 Hz, normally vsync rate) with a "Loading <file>…" overlay over the last
  frame image, skips `renderer.render`, ignores camera input, disables File → Open. When the
  future is ready, the main thread computes the placement, adds the object to the `Scene`, calls
  `renderer.addObject` (BLAS/TLAS build, blocking briefly), resets the camera, and returns to
  `Idle`. Failures add a message and return to `Idle` with the scene unchanged.
- **Rationale**: matches the "freeze with indicator" clarification with the least machinery; the
  GPU build stays on the main thread, so the renderer remains single-threaded.
- **Alternatives**: fully synchronous load (window looks hung, violates FR-011); background GPU
  build on a second queue (unneeded complexity now).

## R11. Camera

- **Decision**: `OrbitCamera {target, distance, yaw, pitch, fovY = 45°}` with pitch clamped to
  ±89°. Default after load: target origin, yaw 45°, pitch 30°, distance `sqrt(3) / sin(fovY/2)
  ≈ 4.53` so the [-1, 1] cube's bounding sphere fits. `CameraController::update(CameraInput, dt)`
  applies left-drag deltas (0.005 rad/pixel) and WASD at 1.5 units/s × dt along the full 3D view
  direction / right vector, moving target and eye together. Input is filled by the UI only while
  the Viewport panel is hovered or focused. `CameraData` sent to the renderer holds
  `inverse(view)` and `inverse(proj)` with the Vulkan Y flip applied in `proj`.
- **Rationale**: spec FR-017–FR-020; pure logic, unit testable, frame-rate independent.
- **Alternatives**: quaternion arcball (no benefit for orbit-with-up-axis).

## R12. Stats display

- **Decision**: `RollingStats` stores `(time, gpuMs)` samples for 0.5 s and frame timestamps for
  FPS; the displayed snapshot refreshes every 0.25 s (≥4 Hz). Clock is injected for tests. Stats
  panel shows: backend name, GPU name, "GPU trace time (avg 0.5 s): X.XX ms", "FPS: N",
  object count. While loading, the last snapshot stays on screen.
- **Rationale**: FR-021–FR-024a; FPS is clearly separate from GPU time (constitution IV).
- **Alternatives**: per-frame raw value (unreadable flicker).

## R13. Shader build

- **Decision**: `cmake/EmbedSpirv.cmake` adds a custom command per shader:
  `glslc --target-env=vulkan1.3 -O` → `.spv` → a generated `.cpp` defining
  `std::array<std::uint32_t, N>`; linked into the owning library. Missing `glslc` → configure
  `FATAL_ERROR` naming the Vulkan SDK. Shaders: `rt_normals/{raygen.rgen, miss.rmiss,
  closest_hit.rchit}` including `rt_normals/rt_common.glsl` (the shared `RtFrameUniforms` block
  and buffer-reference types, also listed as a dependency of the custom commands), and
  `viewport/{present_frame.vert, present_frame.frag}` with their own `ViewportUniforms`.
- **Rationale**: constitution VII (build-time compilation); embedding avoids runtime path lookup.
- **Alternatives**: load `.spv` files next to the binary (breaks when run from another directory).

## R14. System packages (transitive)

- **Decision**: CMake checks for GTK3 (`pkg_check_modules(GTK3 gtk+-3.0)`, needed by
  nativefiledialog-extended) and the X11/Wayland/xkbcommon development packages GLFW needs, and
  fails with the Ubuntu package names to install. Recorded as Complexity #3 in the plan.
- **Rationale**: hard failure at configure time (constitution VII) instead of link errors.
