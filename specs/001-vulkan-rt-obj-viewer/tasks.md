---

description: "Task list for feature 001: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend"
---

# Tasks: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

**Input**: Design documents from `specs/001-vulkan-rt-obj-viewer/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md),
[data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: Included. Constitution VIII requires Catch2 unit tests for all CPU-side logic (bounds and
normalization, OBJ loading through `MeshLoader`, scene operations, device filtering), runnable via
`ctest` without a GPU or display. GPU paths are validated manually with
[quickstart.md](quickstart.md). Write each test task before the implementation task it covers and
confirm it fails first.

**Organization**: Tasks are grouped by user story so each story can be implemented and checked on
its own.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: User story the task belongs to (US1, US2, US3)
- Every task names the exact file(s) it touches

## Path Conventions

Single CMake project at the repository root: `src/<module>/`, `shaders/`, `tests/unit/`,
`tests/data/`, `cmake/`, `third_party/` (see the Project Structure in [plan.md](plan.md)).

## Project-wide rules for every task

- C++23, `-Werror`; no exceptions from project code; fallible functions return
  `std::expected<T, core::Error>`; `VK_ERROR_DEVICE_LOST` / out-of-memory → `core::fatal()`.
- Vulkan-Hpp **plain `vk::` handles only** — no `vk::raii`, no `vk::Unique*`
  (`VULKAN_HPP_NO_EXCEPTIONS`, `VULKAN_HPP_NO_SMART_HANDLE`, `VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1`).
  Every Vulkan object is owned by one move-only class whose destructor destroys handles in reverse
  creation order (research R3).
- No `vk::`/`Vk*`/VMA/GLFW/ImGui types in headers outside `src/render/vulkan_common/`,
  `src/render/vulkan_rt/`, `src/viewport/vulkan/` (and ImGui only in `src/ui/`).
- Project shaders reach every buffer through a buffer device address; the only descriptor is one
  uniform buffer (RT stages share `RtFrameUniforms`; the Viewport has its own `ViewportUniforms`).
- The frame is RGBA32F (`glm::vec4` per pixel, row-major, top row first) in plain buffers end to
  end; no `VkImage` carries the frame (constitution III v1.2.0).

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Repository, build system, and tooling skeleton

- [X] T001 Add the git submodules under `third_party/` and record them in `.gitmodules`: `glm`, `imgui` (branch `docking`), `glfw` (tag 3.4), `VulkanMemoryAllocator`, `rapidobj`, `nativefiledialog-extended`, `Catch2` (v3 tag). Per project preference, write out the exact `git submodule add` commands for the user to run instead of running them.
- [X] T002 Create the top-level `CMakeLists.txt`: `cmake_minimum_required(VERSION 3.28)`, `project(rtx-viewer LANGUAGES CXX)`, `CMAKE_CXX_STANDARD 23` with `CMAKE_CXX_STANDARD_REQUIRED ON` and `CMAKE_CXX_EXTENSIONS OFF`, `CMAKE_EXPORT_COMPILE_COMMANDS ON`, an interface target `rtx_project_options` carrying the compile definitions `GLM_FORCE_RADIANS`, `GLM_FORCE_DEPTH_ZERO_TO_ONE`, `VULKAN_HPP_NO_EXCEPTIONS`, `VULKAN_HPP_NO_SMART_HANDLE`, `VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1`, `include(cmake/...)` for every module from T004–T008 and T010, `enable_testing()`, and `add_subdirectory(src)` + `add_subdirectory(tests)`.
- [X] T003 [P] Create `CMakePresets.json` with `debug` and `release` configure presets (Ninja generator, `binaryDir` `${sourceDir}/build/${presetName}`), plus build and test presets of the same names (test preset: `output.outputOnFailure: true`).
- [X] T004 [P] Create `cmake/Warnings.cmake` defining `rtx_set_warnings(<target>)` that adds `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -Werror` to a project target.
- [X] T005 [P] Create `cmake/FindVulkanTools.cmake`: `find_package(Vulkan 1.3 REQUIRED COMPONENTS glslc)` with a `FATAL_ERROR` explaining how to install or source the Vulkan SDK (`source <sdk>/setup-env.sh`) when Vulkan or `glslc` is missing; `pkg_check_modules` for `gtk+-3.0`, `wayland-client`, `xkbcommon`, `x11`, each failing with the Ubuntu package to install (`libgtk-3-dev`, `libwayland-dev`, `libxkbcommon-dev`, `xorg-dev`) (research R14).
- [X] T006 [P] Create `cmake/EmbedSpirv.cmake` defining `rtx_embed_shaders(TARGET <t> SHADERS <files...>)`: per shader a custom command `${Vulkan_GLSLC_EXECUTABLE} --target-env=vulkan1.3 -O -MD -MF <depfile> <src> -o <spv>` using `DEPFILE` so `#include`d files trigger rebuilds, then `cmake -P` a generator script that writes `<name>_spv.cpp` defining `extern const std::array<std::uint32_t, N> k<Name>Spv` in namespace `rtx::shaders`, plus a generated header `shaders/<name>_spv.hpp` declaring it; adds the sources to `<t>` (research R13).
- [X] T007 [P] Add `.clang-format` (based on LLVM, `ColumnLimit: 100`, `IndentWidth: 4`) and `.clang-tidy` (checks: `bugprone-*`, `cppcoreguidelines-*`, `modernize-*`, `performance-*`, `readability-*` minus noisy ones such as `modernize-use-trailing-return-type`, `readability-magic-numbers`; `WarningsAsErrors: '*'`; `HeaderFilterRegex: 'src/.*'`).
- [X] T008 [P] Create `cmake/QualityGates.cmake` adding custom targets `format-check` (runs `clang-format --dry-run --Werror` over `src/`, `tests/`, `shaders/` C++/GLSL files) and `tidy` (runs `clang-tidy -p ${CMAKE_BINARY_DIR}` over `src/**/*.cpp`); if either tool is missing, the target prints the install hint `sudo apt install clang-format clang-tidy` and fails.
- [X] T009 [P] Create `.gitignore` ignoring `build/`, `.cache/`, `compile_commands.json` at the root.
- [X] T010 Create `cmake/ThirdParty.cmake` (depends on T001): add each submodule with warnings off (`SYSTEM`, `-w`): `glm` (header-only), `glfw` (`GLFW_BUILD_DOCS/TESTS/EXAMPLES OFF`, X11 and Wayland both ON), `Catch2` (`Catch2::Catch2WithMain`, `include(Catch)`), `rapidobj` (header-only target), `nativefiledialog-extended` (GTK backend, default), VMA as an interface target with `VMA_STATIC_VULKAN_FUNCTIONS=0` and `VMA_DYNAMIC_VULKAN_FUNCTIONS=1`, and a static `imgui` library built from `imgui*.cpp` + `backends/imgui_impl_glfw.cpp` + `backends/imgui_impl_vulkan.cpp` with `IMGUI_IMPL_VULKAN_NO_PROTOTYPES` and `IMGUI_IMPL_VULKAN_USE_DYNAMIC_RENDERING` (if required by the imgui version), linking glfw and `Vulkan::Headers`.
- [X] T011 Create `src/CMakeLists.txt` and `tests/CMakeLists.txt` (depends on T002, T004, T010): libraries `rtx_core` (INTERFACE), `rtx_scene`, `rtx_render_api` (CPU only: `renderer.hpp`, device selection, stats), `rtx_vulkan_common`, `rtx_vulkan_rt`, `rtx_viewport_vulkan`, `rtx_ui`, executable `rtx-viewer` from `src/app/`; each project target links `rtx_project_options` and calls `rtx_set_warnings`. `tests/CMakeLists.txt` builds `rtx_unit_tests` from `tests/unit/*.cpp`, linking **only** `rtx_core`, `rtx_scene`, `rtx_render_api`, `Catch2::Catch2WithMain`, defines `RTX_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"`, and registers tests with `catch_discover_tests`. Use placeholder source files where needed so `cmake --preset debug` configures and builds.

**Checkpoint**: `cmake --preset debug && cmake --build --preset debug` succeeds with empty targets.

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Shared types, device selection, the single Vulkan instance, and an empty window with
the dock layout. Every user story depends on this phase.

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [X] T012 [P] Create `src/core/error.hpp`: `enum class ErrorCode { FileNotFound, FileRead, ParseError, IndexOutOfRange, EmptyMesh, DegenerateMesh, NoCapableDevice, Vulkan, Dialog }`, `struct Error { ErrorCode code; std::string message; }`, helper `makeError(ErrorCode, std::string)` returning `std::unexpected<Error>`, and `std::string_view toString(ErrorCode)`.
- [X] T013 [P] Create `src/core/log.hpp`: `logInfo`, `logWarn`, `logError` using `std::print`/`std::println` to stderr with a level prefix, and `[[noreturn]] void fatal(std::string_view message)` that logs and calls `std::abort()`.
- [X] T014 [P] Create `src/scene/mesh.hpp`: `struct Mesh { std::vector<glm::vec3> positions; std::vector<std::uint32_t> indices; }` documenting "Copied verbatim from the OBJ; never modified" and "Triangle list; `size() % 3 == 0`; every index `< positions.size()`"; `struct Aabb { glm::vec3 min; glm::vec3 max; glm::vec3 center() const; float largestExtent() const; }`; strong type `ObjectId` wrapping `std::uint32_t` with equality and ordering.
- [X] T015 [P] Create `src/render/device_info.hpp`: `enum class DeviceType { Discrete, Integrated, Virtual, Cpu, Other }`; bit-flag enum `DeviceCapabilities` with `AccelerationStructure`, `RayTracingPipeline`, `RayQuery`, `BufferDeviceAddress`, `DeferredHostOperations`, `Synchronization2`, `ShaderInt64`, `Timestamps` and `|`, `&`, `hasAll()` helpers; `struct DeviceInfo { std::uint32_t id; std::string name; std::uint32_t vendorId; DeviceType type; std::uint32_t apiVersion; DeviceCapabilities capabilities; }`; `struct BackendRequirements { std::uint32_t minApiVersion; DeviceCapabilities required; }`; `struct DeviceCandidate { DeviceInfo info; bool selectable; std::string reason; }` (data-model.md).
- [X] T016 Create `src/render/renderer.hpp` exactly per [contracts/renderer.md](contracts/renderer.md) (depends on T012, T014, T015): `Extent2D { std::uint32_t width, height; }`, `CameraData { glm::mat4 viewInverse; glm::mat4 projInverse; }`, `FrameView { Extent2D extent; std::span<const glm::vec4> pixels; }` with the lifetime comment "Valid until the next `render`/`addObject`/destruction", `RenderResult { FrameView frame; double gpuTimeMs; }`, and the abstract `Renderer` class (`name()`, `device()`, `addObject(ObjectId, std::shared_ptr<const scene::Mesh>, const glm::mat4&)`, `render(const CameraData&, Extent2D)`). No GPU types.
- [X] T017 [P] Write `tests/unit/device_selection_tests.cpp` (depends on T015): integrated GPU → not selectable, reason "Integrated GPU"; CPU device (llvmpipe-like) → "CPU / software device"; discrete missing `RayTracingPipeline` → reason names `VK_KHR_ray_tracing_pipeline`; discrete with `apiVersion` below 1.3 → reason mentions the API version; first capable discrete among several is picked by `pickDefaultDevice`; no capable device → `Error{NoCapableDevice}` whose message lists every device with its reason; input order is preserved.
- [X] T018 Implement `src/render/device_selection.hpp` and `src/render/device_selection.cpp` (depends on T017): `std::vector<DeviceCandidate> evaluateDevices(std::span<const DeviceInfo>, const BackendRequirements&)` and `std::expected<DeviceInfo, core::Error> pickDefaultDevice(std::span<const DeviceCandidate>)` per research R5 (pure CPU, no Vulkan includes); make T017 pass.
- [X] T019 Create `src/render/vulkan_common/vk_internal.hpp` (Vulkan directories only): includes `<vulkan/vulkan.hpp>` and `vk_mem_alloc.h`; `std::expected<void, core::Error> check(vk::Result, std::string_view what)` and `template <class T> std::expected<T, core::Error> unwrap(vk::ResultValue<T>, std::string_view what)` that build messages with `vk::to_string` and call `core::fatal` for `eErrorDeviceLost`, `eErrorOutOfHostMemory`, `eErrorOutOfDeviceMemory`; accessor `vk::Instance instanceHandle(const VulkanInstance&)`; a small move-only `Buffer` wrapper (`vk::Buffer`, `VmaAllocation`, mapped pointer, device address, size) with `destroy(VmaAllocator)` used by the backends.
- [X] T020 [P] Create `src/render/vulkan_common/vma_impl.cpp` containing the single `#define VMA_IMPLEMENTATION` + `#include "vk_mem_alloc.h"` (warnings suppressed locally with `#pragma GCC diagnostic`).
- [X] T021 Implement `src/render/vulkan_common/vulkan_instance.hpp` and `src/render/vulkan_common/vulkan_instance.cpp` (depends on T019): opaque pimpl class `VulkanInstance` (public header has no Vk types); `static std::expected<std::unique_ptr<VulkanInstance>, core::Error> create(std::span<const char* const> requiredExtensions)` that defines `VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE`, initializes the default dispatcher from `vkGetInstanceProcAddr`, creates the single `vk::Instance` (API 1.3, the GLFW-required extensions passed in, `VK_LAYER_KHRONOS_validation` + debug utils messenger in debug builds when available, logging messages via `core::log`), then `VULKAN_HPP_DEFAULT_DISPATCHER.init(instance)`; `std::vector<DeviceInfo> devices() const`; destructor destroys the messenger then the instance.
- [X] T022 Implement `src/render/vulkan_common/vk_device_query.cpp` (depends on T021): convert each `vk::PhysicalDevice` to `DeviceInfo` (id = enumeration index; type mapping; `apiVersion`; capability flags from the extension list `VK_KHR_acceleration_structure`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_ray_query`, `VK_KHR_deferred_host_operations` and the feature chain `bufferDeviceAddress`, `synchronization2`, `shaderInt64`, `accelerationStructure`, `rayTracingPipeline`; `Timestamps` set when a graphics+compute queue family has `timestampValidBits > 0`); used by `VulkanInstance::devices()`.
- [X] T023 [P] Create `src/viewport/viewport.hpp` exactly per [contracts/viewport.md](contracts/viewport.md): `isOpen()`, `beginFrame()`, `uploadFrame(const render::FrameView&)`, `drawFrame()`, `endFrame()`, `presentDeviceName()`; plus declaration of `createVulkanViewport(const VulkanInstance&, std::optional<std::uint32_t> preferredDeviceId)` in `src/viewport/vulkan/vulkan_viewport.hpp`. No Vulkan or ImGui types in either header.
- [X] T024 Implement `src/viewport/vulkan/swapchain.hpp` and `src/viewport/vulkan/swapchain.cpp`: `vk::SurfaceFormatKHR chooseSurfaceFormat(std::span<const vk::SurfaceFormatKHR>, bool preferSrgb)` preferring `B8G8R8A8_UNORM`, `R8G8B8A8_UNORM`, `A2B10G10R10_UNORM_PACK32`, else the first reported (when `preferSrgb`, prefer any `*_SRGB` first); `bool isSrgb(vk::Format)`; move-only `Swapchain` class (create/recreate for a framebuffer size, FIFO present mode, image views, out-of-date/suboptimal handling, zero-size returns "skip").
- [X] T025 Implement `src/viewport/vulkan/vulkan_viewport.cpp` (depends on T021, T023, T024): GLFW window titled `rtx-viewer` (1600×900, resizable), surface; presentation device = `preferredDeviceId` if it can present and has `bufferDeviceAddress`, `shaderInt64`, `dynamicRendering`, else the first device that can; its own `vk::Device` + graphics/present queue (dispatcher initialized for it) and VMA allocator with `VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT`; 2 frames in flight (command buffers, fences, semaphores); dynamic rendering; Dear ImGui context with docking enabled, `ImGui_ImplVulkan_LoadFunctions` through the dispatcher, `ImGui_ImplGlfw_InitForVulkan`, `ImGui_ImplVulkan_Init` for the swapchain format; `beginFrame` polls events and starts the ImGui frame (returns false while minimized), `endFrame` renders ImGui and presents, recreating the swapchain on resize. `uploadFrame`/`drawFrame` are left as no-op stubs until T051. Destructor waits idle and destroys everything in reverse order.
- [X] T026 [P] Implement `src/ui/messages.hpp` and `src/ui/messages.cpp`: `MessageLog` storing messages newest first with `add(std::string)`, `clear()`, and `draw()` rendering a `Messages` section with a `Clear` button (contracts/ui.md).
- [X] T027 Implement `src/ui/main_window.hpp` and `src/ui/main_window.cpp` (depends on T026): full-window dockspace; menu bar `File` → `Open OBJ…` (shortcut `Ctrl+O`, enabled flag supplied by the caller) and `Quit` (`Ctrl+Q`); dockable `Viewport` panel (center, largest) and `Stats` panel (right) laid out with the DockBuilder on first run; API `MainWindow::draw(const UiState&) -> UiActions` where `UiState` carries backend name, GPU name, object count, loading file name, no-device message, open-enabled flag and `UiActions` reports `openRequested`, `quitRequested`, `viewportContentSize` (framebuffer pixels), `viewportContentOrigin`, `viewportHovered`, `viewportFocused`. The Viewport panel calls a callback to draw the frame.
- [X] T028 Implement `src/app/main.cpp`, `src/app/application.hpp`, `src/app/application.cpp` (depends on T018, T021, T025, T027): `glfwInit`, `VulkanInstance::create(glfwGetRequiredInstanceExtensions)`, `createVulkanViewport(instance, std::nullopt)`, main loop `while (viewport.isOpen()) { if (!beginFrame()) continue; ui.draw(...); endFrame(); }`, `Quit` closes the window, errors from `endFrame` are logged and end the loop; shutdown order: renderer (later) → viewport → instance → `glfwTerminate`.

**Checkpoint**: the app opens a window with the dockspace, menu, empty `Viewport` and `Stats`
panels; `ctest --preset debug` runs the device selection tests and passes.

---

## Phase 3: User Story 1 - Open an OBJ file and see the model (Priority: P1) 🎯 MVP

**Goal**: Open OBJ files through a native dialog; each becomes an object in the scene, normalized
into [-1, 1], ray traced by the Vulkan RT pipeline backend as flat world-space normals, shown 1:1
in the Viewport panel.

**Independent Test**: Launch, open `tests/data/cube.obj` → centered cube, each face one flat color
(+X face mostly red, +Y mostly green, +Z mostly blue); open a second file → both visible; invalid
file → error message, scene unchanged (quickstart #1–5, #8–10, #12, #13).

### Tests for User Story 1 ⚠️

> Write these first and confirm they fail before implementation.

- [X] T029 [P] [US1] Create OBJ fixtures in `tests/data/`: `cube.obj` (unit cube, 8 vertices, 12 triangles, outward CCW winding), `quad_faces.obj` (quads plus one pentagon), `groups.obj` (two `o` blocks), `offset_huge.obj` (coordinates around 1e5 with extent ~1e3), `tiny.obj` (sub-millimeter extent ~1e-4), `plane.obj` (all z = 0), `point.obj` (faces whose vertices are all identical), `empty.obj` (no faces, a few `v` lines), `bad_index.obj` (face index past the vertex list), `missing_mtl.obj` (`mtllib nonexistent.mtl` + `usemtl`), `negative_indices.obj` (relative `-1 -2 -3` faces), `with_normals.obj` (`vn`/`vt` present), `garbage.obj` (binary bytes).
- [X] T030 [P] [US1] Write `tests/unit/bounds_tests.cpp`: `computeAabb` covers only vertices referenced by `indices`; `normalizationMatrix` maps `center()` to the origin and the largest extent to exactly [-1, 1] (check transformed AABB corners with `Catch::Approx`), applies a uniform scale (aspect preserved), works for flat meshes, and the input `Mesh` is unchanged.
- [X] T031 [P] [US1] Write `tests/unit/obj_mesh_loader_tests.cpp` covering every row of the OBJ rules table in [contracts/mesh-loader.md](contracts/mesh-loader.md) with the T029 fixtures: triangle counts after triangulation (pentagon → 3 triangles), groups merged, `vn`/`vt`/`mtllib` ignored and missing `.mtl` not an error, negative indices resolved, positions identical to the file, `FileNotFound` (message contains the file name), `ParseError`/`FileRead` for `garbage.obj`, `IndexOutOfRange`, `EmptyMesh` and `DegenerateMesh` (both messages contain "contains no renderable geometry"), and `extensions()` returns `{"obj"}`.
- [X] T032 [P] [US1] Write `tests/unit/scene_tests.cpp`: scene starts empty; `add` appends in insertion order; ids are unique, "monotonically increasing, never reused"; `name` is the file name without directory; `bounds == computeAabb(mesh)`; `placement == normalizationMatrix(bounds)`; two adds keep both objects.
- [X] T033 [P] [US1] Write `tests/unit/camera_tests.cpp` (default view part): after `reset`, target `(0,0,0)`, yaw 45°, pitch 30°, `fovY` 45°, distance `sqrt(3) / sin(fovY/2)` (≈ 4.53); all 8 corners of the [-1, 1] cube project inside NDC for aspect ratios 0.5, 1, and 2; `toCameraData(aspect)` returns exact inverses of view and projection (product ≈ identity) and the projection has the Vulkan Y flip.

### Implementation for User Story 1

- [X] T034 [P] [US1] Implement `src/scene/bounds.hpp` and `src/scene/bounds.cpp` (`computeAabb`, `normalizationMatrix(b) = scale(2 / largestExtent) * translate(-center)`) to pass T030.
- [X] T035 [P] [US1] Implement `src/scene/mesh_loader.hpp` (interface per [contracts/mesh-loader.md](contracts/mesh-loader.md)) and `src/scene/obj_mesh_loader.hpp`/`.cpp` using `rapidobj::ParseFile(path, rapidobj::MaterialLibrary::Ignore())` + `rapidobj::Triangulate`, merging all shapes, copying `attributes.positions` verbatim and taking `position_index` only; map rapidobj errors to `FileNotFound`/`FileRead`/`ParseError`/`IndexOutOfRange` with messages that include the file name (and line number when available); reject `indices.size() < 3` as `EmptyMesh` and zero extent on all axes as `DegenerateMesh`; thread-safe `load`. Pass T031.
- [X] T036 [US1] Implement `src/scene/scene.hpp` and `src/scene/scene.cpp` (depends on T034): `SceneObject { ObjectId id; std::string name; std::shared_ptr<const Mesh> mesh; Aabb bounds; glm::mat4 placement; }`, `Scene::add(std::string name, std::shared_ptr<const Mesh>) -> const SceneObject&`, `objects()`, `size()`. Pass T032.
- [X] T037 [P] [US1] Implement `src/scene/camera.hpp` and `src/scene/camera.cpp` (orbit model only): `OrbitCamera { glm::vec3 target; float distance; float yaw; float pitch; float fovY; }` with `reset()`, `eye()`, `forward()`, `right()`, `view()`, `projection(aspect)` (`perspective(fovY, aspect, 0.01, 100)` with Y flipped), `toCameraData(aspect)`; pitch "clamped to [-89°, 89°]". Pass T033.
- [X] T038 [US1] Create `shaders/rt_normals/rt_common.glsl`: `#extension` lines for `GL_EXT_ray_tracing`, `GL_EXT_buffer_reference`, `GL_EXT_scalar_block_layout`, `GL_EXT_shader_explicit_arithmetic_types_int64`; `layout(set = 0, binding = 0, std140) uniform RtFrameUniforms { mat4 viewInverse; mat4 projInverse; uint64_t tlasAddress; uint64_t outputAddress; uint64_t objectsAddress; uvec2 extent; vec4 backgroundColor; }`; buffer_reference types `OutputTexels { vec4 texels[]; }`, `Positions { vec3 p[]; }` (scalar), `Indices { uint i[]; }`, `ObjectTable { ObjectGeometry objects[]; }` with `struct ObjectGeometry { uint64_t vertexAddress; uint64_t indexAddress; }`; `struct RayPayload { vec4 color; }`.
- [X] T039 [P] [US1] Create `shaders/rt_normals/raygen.rgen` (includes `rt_common.glsl`): pixel center → NDC → direction via `projInverse`/`viewInverse`; `traceRayEXT(accelerationStructureEXT(tlasAddress), gl_RayFlagsOpaqueEXT, 0xFF, 0, 0, 0, origin, 0.0, dir, 1e6, 0)` with **no culling flags**; write `payload.color` to `OutputTexels(outputAddress).texels[y * extent.x + x]`.
- [X] T040 [P] [US1] Create `shaders/rt_normals/miss.rmiss` (includes `rt_common.glsl`): `payload.color = backgroundColor` (set on the host to `(0.1, 0.1, 0.1, 1.0)`).
- [X] T041 [P] [US1] Create `shaders/rt_normals/closest_hit.rchit` (includes `rt_common.glsl`): read `ObjectTable(objectsAddress).objects[gl_InstanceCustomIndexEXT]`, fetch the three indices at `3 * gl_PrimitiveID` and their positions, `n = cross(p1 - p0, p2 - p0)` in object space, `n = normalize(n * mat3(gl_WorldToObjectEXT))`, **no flip toward the ray**, `payload.color = vec4(n * 0.5 + 0.5, 1.0)`.
- [X] T042 [US1] Register the RT shaders in `src/CMakeLists.txt` with `rtx_embed_shaders(TARGET rtx_vulkan_rt SHADERS shaders/rt_normals/raygen.rgen shaders/rt_normals/miss.rmiss shaders/rt_normals/closest_hit.rchit)` and confirm `rt_common.glsl` edits trigger a rebuild.
- [X] T043 [US1] Implement `src/render/vulkan_rt/frame_targets.hpp` and `src/render/vulkan_rt/frame_targets.cpp`: move-only `FrameTargets` owning the device-local **output buffer** (`width*height*16` bytes, `STORAGE_BUFFER | SHADER_DEVICE_ADDRESS | TRANSFER_SRC`), the host-visible persistently mapped **readback buffer** (`AUTO_PREFER_HOST`, `HOST_ACCESS_RANDOM`, `TRANSFER_DST`), the host-visible **uniform buffer** for `RtFrameUniforms` (a C++ mirror struct with std140 `static_assert`s on offsets), and a 2-entry timestamp `vk::QueryPool`; `ensureExtent(Extent2D)` recreates the buffers on size change.
- [X] T044 [US1] Implement `src/render/vulkan_rt/acceleration_structures.hpp` and `src/render/vulkan_rt/acceleration_structures.cpp`: per object upload positions and indices through a staging buffer into buffers with `SHADER_DEVICE_ADDRESS | ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_KHR | STORAGE_BUFFER`; build one BLAS (opaque triangles, `R32G32B32_SFLOAT` positions, `UINT32` indices, `PREFER_FAST_TRACE`); maintain the `ObjectGeometry` table buffer; rebuild the TLAS from scratch with one instance per object (transform = placement as 3×4 row-major, `instanceCustomIndex` = object slot, mask `0xFF`, flag `TRIANGLE_FACING_CULL_DISABLE`), including a valid TLAS with zero instances for an empty scene; scratch buffers aligned to `minAccelerationStructureScratchOffsetAlignment`; one-time command buffers waited on a fence; destruction in reverse order.
- [X] T045 [US1] Implement `src/render/vulkan_rt/rt_pipeline.hpp` and `src/render/vulkan_rt/rt_pipeline.cpp`: descriptor set layout with a single `UNIFORM_BUFFER` at set 0 binding 0 visible to `RAYGEN | CLOSEST_HIT | MISS`, its pool and set (pointing at the `FrameTargets` uniform buffer), pipeline layout with **no push constants**, ray tracing pipeline from the embedded SPIR-V (groups: raygen, miss, triangle hit group), and the SBT buffer with regions aligned to `shaderGroupHandleAlignment`/`shaderGroupBaseAlignment`.
- [X] T046 [US1] Implement `src/render/vulkan_rt/vulkan_rt_renderer.hpp` (public: `requirements()`, `createVulkanRtRenderer(const VulkanInstance&, std::uint32_t deviceId)`, no Vk types) and `src/render/vulkan_rt/vulkan_rt_renderer.cpp` (depends on T043–T045): `requirements()` = API 1.3 + `AccelerationStructure | RayTracingPipeline | BufferDeviceAddress | DeferredHostOperations | Synchronization2 | ShaderInt64 | Timestamps`; device creation with the needed extensions and feature chain, one graphics+compute queue, command pool, VMA allocator (BDA flag); `name()` = `"Vulkan RT pipeline"`; `addObject` (invalidates the last `FrameView`); `render`: `ensureExtent`, write `RtFrameUniforms` (camera inverses, TLAS/output/objects addresses, extent, background `(0.1, 0.1, 0.1, 1.0)`), record reset queries → `writeTimestamp2(ALL_COMMANDS, 0)` → `traceRaysKHR(extent)` → `writeTimestamp2(ALL_COMMANDS, 1)` → buffer barrier (RT shader write → transfer read) → `copyBuffer(output → readback)`, submit, wait on fence, read 64-bit query results with `WAIT`, `gpuTimeMs = (t1 - t0 masked by timestampValidBits) * timestampPeriod / 1e6`, return the readback buffer as `std::span<const glm::vec4>` per [contracts/renderer.md](contracts/renderer.md) rules 1–9.
- [X] T047 [P] [US1] Create `shaders/viewport/present_frame.vert`: fullscreen triangle from `gl_VertexIndex`, no vertex buffers.
- [X] T048 [P] [US1] Create `shaders/viewport/present_frame.frag`: `layout(set = 0, binding = 0, std140) uniform ViewportUniforms { uint64_t frameAddress; uvec2 frameExtent; ivec2 panelOrigin; uint srgbCompensate; }`; buffer_reference `FrameTexels { vec4 texels[]; }`; `ivec2 p = ivec2(gl_FragCoord.xy) - panelOrigin`; discard outside `frameExtent`; read `texels[p.y * frameExtent.x + p.x]`; if `srgbCompensate != 0` apply the exact sRGB→linear curve per channel; output with alpha 1.
- [X] T049 [US1] Register the viewport shaders in `src/CMakeLists.txt` with `rtx_embed_shaders(TARGET rtx_viewport_vulkan SHADERS shaders/viewport/present_frame.vert shaders/viewport/present_frame.frag)`.
- [X] T050 [US1] Implement `src/viewport/vulkan/frame_presenter.hpp` and `src/viewport/vulkan/frame_presenter.cpp`: per frame in flight a host-visible staging buffer, a device-local RGBA32F **frame buffer** (`STORAGE_BUFFER | SHADER_DEVICE_ADDRESS | TRANSFER_DST`) and a host-visible `ViewportUniforms` buffer (C++ mirror with std140 `static_assert`s); descriptor set layout with one `UNIFORM_BUFFER` (fragment stage); graphics pipeline for the swapchain format via dynamic rendering (recreated when the format changes); `upload(cmd, FrameView)` = `memcpy` → `copyBuffer` → buffer barrier (transfer write → fragment shader read); `draw()` reserves the content area with `ImGui::Dummy` and registers an `ImDrawList::AddCallback` that, using `ImGui_ImplVulkan_RenderState` from `ImGui::GetPlatformIO().Renderer_RenderState`, binds the pipeline and descriptor set, sets viewport/scissor to the panel clip rect, writes `panelOrigin` (framebuffer pixels) and `srgbCompensate = isSrgb(swapchainFormat)`, draws 3 vertices, then adds `ImDrawCallback_ResetRenderState`.
- [X] T051 [US1] Complete `src/viewport/vulkan/vulkan_viewport.cpp` and `src/viewport/vulkan/swapchain.cpp` (depends on T050): implement `uploadFrame` and `drawFrame` via `FramePresenter` (no-op `drawFrame` before the first upload), and in debug builds read `RTX_VIEWER_PREFER_SRGB=1` to pass `preferSrgb = true` to `chooseSurfaceFormat`.
- [X] T052 [US1] Implement `src/app/model_loading.hpp` and `src/app/model_loading.cpp`: `std::optional<std::filesystem::path> openObjDialog()` using nativefiledialog-extended with filters `OBJ files (*.obj)` and `All files` (`NFD_Init` once; cancel → `std::nullopt` without a message; dialog error → `Error{Dialog}`); `ModelLoad` running `ObjMeshLoader::load` on a `std::jthread` with `isReady()`/`take()` returning `std::expected<std::shared_ptr<const Mesh>, Error>` plus the file name.
- [X] T053 [US1] Extend `src/app/application.cpp` and `src/app/application.hpp` (depends on T036, T037, T046, T051, T052): pick the device with `evaluateDevices(instance.devices(), vulkan_rt::requirements())` + `pickDefaultDevice`; on failure enter `NoDevice` (message `Ray traced rendering is not available: <reason per device>`, GPU `none`, File → Open still enabled, objects kept in the `Scene` only); else create the renderer and the viewport with `preferredDeviceId` = the chosen id. State machine per [data-model.md](data-model.md): `Idle` → (dialog confirmed) → `Loading` (no `render` calls, camera input ignored, Open disabled, window keeps drawing the overlay) → on success `scene.add` → `renderer.addObject` → `camera.reset()` → `Idle`; on failure add `Failed to load <file name>: <reason>` and return to `Idle` with the scene unchanged. In `Idle` with a non-zero Viewport content size: `renderer.render(camera.toCameraData(aspect), extent)` → `viewport.uploadFrame` → `viewport.drawFrame`; zero size → skip rendering. Render errors are added to the messages.
- [X] T054 [US1] Extend `src/ui/main_window.cpp` (depends on T053): Viewport panel draws the frame via the callback at 1:1 framebuffer pixels (account for `DisplayFramebufferScale`), shows the overlay text `Loading <file name>…` centered over the frozen image while loading, shows the no-device message instead of a frame; Stats panel shows `Backend: Vulkan RT pipeline`, `GPU: <device name>` (or `GPU: none`), `Objects: <count>`, and the `Messages` area; `Open OBJ…` disabled while loading.

**Checkpoint**: User Story 1 works end to end and can be demoed alone (quickstart #1–5, #8–10,
#12, #13); `ctest` passes.

---

## Phase 4: User Story 2 - Navigate around the model (Priority: P2)

**Goal**: Left-drag orbits the camera; W/A/S/D move it; input only while the Viewport panel is
hovered or focused.

**Independent Test**: With any model loaded, drag and hold each of W/A/S/D: the view orbits
without flipping over the poles and moves at a speed independent of FPS; with the mouse over the
Stats panel, W does nothing (quickstart #6, #7).

### Tests for User Story 2 ⚠️

- [X] T055 [P] [US2] Add controller tests to `tests/unit/camera_tests.cpp`: drag of (100, 0) px changes yaw by 0.5 rad (0.005 rad/pixel) and keeps target; vertical drag changes pitch and pitch stays within [-89°, 89°] after large drags; W for `dt` = 1 s moves eye and target by 1.5 units along `forward()`; S opposite; A/D along ∓`right()` (perpendicular to forward); two updates with `dt` = 0.5 equal one with `dt` = 1.0 (frame-rate independent); zero `CameraInput` leaves the camera unchanged.

### Implementation for User Story 2

- [X] T056 [US2] Implement `CameraInput { glm::vec2 dragDelta; bool forward, back, left, right; }` and `CameraController::update(OrbitCamera&, const CameraInput&, float dtSeconds)` (rotation 0.005 rad/pixel, translation 1.5 units/s × dt moving `target` so the eye follows) in `src/scene/camera.hpp` and `src/scene/camera.cpp`. Pass T055.
- [X] T057 [US2] Extend `src/ui/main_window.cpp` and `src/ui/main_window.hpp`: fill `CameraInput` from ImGui IO only while the Viewport panel is hovered or focused (`ImGui::IsWindowHovered`/`IsWindowFocused`); drag only while the left mouse button is held after a press that started inside the panel; keys via `ImGui::IsKeyDown(ImGuiKey_W/A/S/D)`, ignored when `io.WantTextInput`; return zeroed input otherwise; expose it in `UiActions`.
- [X] T058 [US2] Extend `src/app/application.cpp`: measure `dt` with `glfwGetTime()` per loop iteration and call `CameraController::update` in `Idle` only (input ignored in `Loading` and `NoDevice`).

**Checkpoint**: User Stories 1 and 2 work together; navigation does not affect loading or errors.

---

## Phase 5: User Story 3 - See how long each frame takes to render (Priority: P3)

**Goal**: The Stats panel shows the average GPU trace time over 0.5 s (ms, 2 decimals) and FPS,
refreshed at least 4 times per second.

**Independent Test**: Load a model; `GPU trace time (avg 0.5 s)` and `FPS` are visible and update
while moving; a heavier model changes the value; while loading, the last values stay
(quickstart #1, #11).

### Tests for User Story 3 ⚠️

- [X] T059 [P] [US3] Write `tests/unit/render_stats_tests.cpp` with an injected fake clock: snapshot invalid before any sample; average equals the mean of samples within the last 0.5 s and drops older ones; snapshot changes at most every 0.25 s (≥ 4 Hz refresh); FPS equals frame ticks in the window divided by 0.5 s; without new samples (loading), the last snapshot is kept unchanged.

### Implementation for User Story 3

- [X] T060 [US3] Implement `src/render/render_stats.hpp` and `src/render/render_stats.cpp`: `RollingStats` with an injectable clock (`std::function<std::chrono::steady_clock::time_point()>`), `addGpuSample(double ms)`, `addFrameTick()`, `snapshot() -> { double avgGpuMs; double fps; bool valid; }`, window 0.5 s, refresh interval 0.25 s. Pass T059.
- [X] T061 [US3] Extend `src/app/application.cpp`: after each successful `render` call `addGpuSample(result.gpuTimeMs)` and `addFrameTick()`; nothing is added in `Loading`/`NoDevice`; pass the snapshot to `UiState`.
- [X] T062 [US3] Extend `src/ui/main_window.cpp`: Stats panel lines `GPU trace time (avg 0.5 s): <x.xx> ms` (`std::format("{:.2f}")`) and `FPS: <n>` as separate labels below `GPU:`; show `—` while the snapshot is invalid.

**Checkpoint**: All three user stories are functional; quickstart #1–#13 can be run.

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: Quality gates, isolation checks, and end-to-end validation

- [X] T063 [P] Add `tests/isolation_check.cmake` and register it in `tests/CMakeLists.txt` as a CTest test (`cmake -P`): fail if any header under `src/core`, `src/scene`, `src/render/*.hpp` (top level only), `src/render/vulkan_common/vulkan_instance.hpp`, `src/render/vulkan_rt/vulkan_rt_renderer.hpp`, `src/viewport/viewport.hpp`, `src/viewport/vulkan/vulkan_viewport.hpp`, `src/app` contains `vulkan.h`, `vulkan.hpp`, `vk::`, `Vk[A-Z]`, `VmaAllocation`, `GLFW`, or `ImGui`; also fail if `vk::raii` or `vk::Unique` appears anywhere in `src/` (constitution II, research R3).
- [X] T064 [P] Write `README.md` at the repository root: purpose (one paragraph), prerequisites and the `apt` line from [quickstart.md](quickstart.md), submodule init, configure/build/test/run commands, and a link to the constitution and this feature's spec.
- [ ] T065 Run the `format-check` and `tidy` targets and fix every finding in `src/`, `tests/`, and `shaders/`.
- [ ] T066 Build the `release` preset from scratch and fix any warning (zero warnings with `-Werror`) across all project targets in `src/` and `tests/`.
- [ ] T067 Run the debug build with `VK_LAYER_KHRONOS_validation` through quickstart #1–#10 and fix all validation errors and warnings (including destruction order on exit) in `src/render/vulkan_rt/` and `src/viewport/vulkan/`.
- [ ] T068 Run all manual scenarios in [quickstart.md](quickstart.md) (#1–#13) and record pass/fail with notes in `specs/001-vulkan-rt-obj-viewer/validation.md`.
- [ ] T069 Propose the constitution PATCH listed in the plan's Complexity Tracking (layout modules `src/core` and `src/render/vulkan_common`; transitive system packages GTK3, X11/Wayland/xkbcommon dev headers in Principle VII) for `.specify/memory/constitution.md` via `/speckit-constitution`.

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: no dependencies; T010 needs T001 (submodules present); T011 needs T002, T004, T010.
- **Foundational (Phase 2)**: depends on Setup; blocks every user story.
- **US1 (Phase 3)**: depends on Foundational.
- **US2 (Phase 4)**: depends on Foundational; its runtime check needs US1's render path (T053/T054), but T055–T056 (camera logic + tests) can start right after Phase 2.
- **US3 (Phase 5)**: depends on Foundational; T059–T060 (stats logic + tests) can start right after Phase 2; T061–T062 need US1's render loop (T053/T054).
- **Polish (Phase 6)**: after the desired stories are complete.

### User Story Dependencies

- **US1 (P1)**: independent; the MVP.
- **US2 (P2)**: CPU logic independent; UI wiring touches `main_window.cpp` and `application.cpp` after US1.
- **US3 (P3)**: CPU logic independent; UI wiring touches `main_window.cpp` and `application.cpp` after US1.

### Within Each User Story

- Tests first (must fail), then CPU logic, then GPU code, then app/UI wiring.
- US1 order: T029–T033 → T034–T037 → T038 → T039–T041 → T042 → T043–T045 → T046 → T047–T049 → T050 → T051 → T052 → T053 → T054.
- Tasks editing the same file are sequential: `src/CMakeLists.txt` (T042, T049), `src/app/application.cpp` (T053, T058, T061), `src/ui/main_window.cpp` (T054, T057, T062), `src/scene/camera.cpp` (T037, T056), `tests/unit/camera_tests.cpp` (T033, T055).

### Parallel Opportunities

- Setup: T003–T009 together after T002.
- Foundational: T012–T015 together; T017, T020, T023, T026 alongside other work.
- US1: T029–T033 (tests and fixtures) together; T034, T035, T037 together; T039–T041 together; T047–T048 together.
- After Phase 2: T055–T056 (US2 logic) and T059–T060 (US3 logic) can run in parallel with US1 GPU work.

---

## Parallel Example: User Story 1

```bash
# Tests and fixtures together:
Task: "Create OBJ fixtures in tests/data/"
Task: "Write tests/unit/bounds_tests.cpp"
Task: "Write tests/unit/obj_mesh_loader_tests.cpp"
Task: "Write tests/unit/scene_tests.cpp"
Task: "Write tests/unit/camera_tests.cpp (default view part)"

# Ray tracing shaders together (after rt_common.glsl):
Task: "Create shaders/rt_normals/raygen.rgen"
Task: "Create shaders/rt_normals/miss.rmiss"
Task: "Create shaders/rt_normals/closest_hit.rchit"
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Phase 1: Setup → 2. Phase 2: Foundational → 3. Phase 3: US1.
4. **Stop and validate** with quickstart #1–5, #8–10, #12, #13 and `ctest`.

### Incremental Delivery

1. Setup + Foundational → empty docked window, device selection tested.
2. US1 → open and see models (MVP).
3. US2 → navigation.
4. US3 → GPU trace time and FPS.
5. Polish → quality gates, validation layers clean, quickstart recorded.

---

## Notes

- 69 tasks: Setup 11, Foundational 17, US1 26, US2 4, US3 4, Polish 7.
- [P] = different files and no dependency on an unfinished task.
- Commit after each task or logical group; stop at any checkpoint to validate.
- Never put backend types in shared headers; T063 enforces this automatically.
