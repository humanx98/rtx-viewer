# Implementation Plan: View an OBJ Model with the Vulkan Ray Tracing Pipeline Backend

**Branch**: `001-vulkan-rt-obj-viewer` (feature id; work currently on `main`, no git branch created)
| **Date**: 2026-11-06 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/001-vulkan-rt-obj-viewer/spec.md`

## Summary

Build the first runnable slice of rtx-viewer: a GLFW + Dear ImGui (docking) desktop window with a
"Viewport" panel and a "Stats" panel. The user opens OBJ files through a native dialog; each file
is parsed off the main thread (rapidobj), normalized into the [-1, 1] cube by an instance matrix,
and added to an in-memory scene. The only backend, `VulkanRtRenderer`, builds one BLAS per object
and a TLAS over all objects, traces one primary ray per pixel with `VK_KHR_ray_tracing_pipeline`,
writes the flat world-space normal (or a constant background) into a plain RGBA32F GPU buffer
(4 floats per pixel), measures the trace dispatch with GPU timestamps, and copies the buffer to a
host-visible buffer. All shader buffers (output, vertices, indices, object table, TLAS) are
reached by device address from one uniform buffer shared by raygen, closest hit, and miss. The
Vulkan `Viewport` copies that RGBA32F frame into its own RGBA32F GPU buffer on its own `VkDevice`
and draws it with its own fragment shader (own uniform buffer, buffer address) inside the ImGui
panel, into a swapchain of whatever format the surface supports. Camera
(orbit + WASD), device selection, OBJ loading, scene, and stats averaging are pure CPU modules
covered by Catch2 tests. Details: [research.md](research.md), [data-model.md](data-model.md),
[contracts/](contracts/), [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: C++23; GCC 15.2 on the dev machine (constitution minimum GCC 14 / Clang 18)

**Primary Dependencies**: Vulkan SDK 1.4.363.1 (Vulkan-Hpp plain `vk::` handles — no `vk::raii`/`vk::Unique*`; `glslc`), GLFW 3.4,
Dear ImGui (docking branch, `imgui_impl_glfw` + `imgui_impl_vulkan`), VulkanMemoryAllocator,
glm, rapidobj, nativefiledialog-extended (GTK3 backend), Catch2 v3 — all except the SDK as git
submodules under `third_party/`

**Storage**: N/A (OBJ files are read only; no scene persistence)

**Testing**: Catch2 v3 unit tests run by `ctest`; no GPU, display, or Vulkan runtime needed

**Target Platform**: Linux x86-64, X11 or Wayland session, a discrete GPU with
`VK_KHR_ray_tracing_pipeline` (dev machine: AMD Radeon RX 6800M, RADV)

**Project Type**: desktop application (single CMake project, one executable + CPU-logic libraries)

**Performance Goals**: none as pass/fail in this feature (spec clarification); FPS and the 0.5 s
average GPU trace time are displayed

**Constraints**: RGBA32F frame end-to-end in plain GPU buffers, no images (constitution III);
shader buffers only via buffer device address, one shared uniform buffer for all RT stages and a
separate one for the Viewport; GPU time covers only
`vkCmdTraceRaysKHR` (constitution IV); one `VkInstance`, separate `VkDevice` for Renderer and
Viewport; no backend types in shared headers; warnings as errors; window keeps redrawing at
≥10 Hz while a model loads

**Scale/Scope**: a scene of a few objects of up to ~1M triangles each; viewport up to ~4K pixels;
one backend; ~25 source files plus shaders and tests

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How this plan complies |
|-----------|--------|------------------------|
| I. Modern C++ Toolchain | PASS | C++23, CMake ≥3.28 + Ninja presets, GCC 15, `-Werror` on project targets, third-party built as SYSTEM with warnings off. Recoverable failures return `std::expected<T, Error>` (Vulkan-Hpp built with `VULKAN_HPP_NO_EXCEPTIONS`, see research R3); device lost / OOM log then `std::abort`. clang-format/clang-tidy configs committed; tools must be installed (quickstart). |
| II. Backend Isolation | PASS (see Complexity #1) | `Renderer` interface in `src/render/renderer.hpp` uses only glm/std/project types. `VulkanRtRenderer` lives in `src/render/vulkan_rt/`; its public header exposes only a factory. Renderer is created for a given device id and can be destroyed and re-created (app re-adds all scene objects). Normal output defined once in the shared contract. |
| III. Renderer / Viewport Decoupling | PASS (with constitution v1.2.0) | Renderer: RGBA32F GPU buffer → copy to host-visible readback buffer → fence wait → `FrameView` span. Viewport: memcpy into its own staging buffer → its own RGBA32F GPU buffer → its own fragment shader inside the ImGui panel. Buffers on both sides, no images. Separate `VkDevice`s and separate uniform buffers, one shared `VkInstance`. Surface format chosen from what the surface reports, UNORM preferred, sRGB compensated in the fragment shader (research R8). No GPU interop. |
| IV. Measurable Performance | PASS | Two `vkCmdWriteTimestamp2` around `vkCmdTraceRaysKHR` only; AS builds, readback, upload excluded. Shown as average ms over 0.5 s, labeled with backend name; FPS shown separately. |
| V. Normalized Scene Model | PASS | Scene = list of objects (mesh + `glm::mat4`); CPU AABB → placement matrix, vertices untouched; `MeshLoader` interface with `ObjMeshLoader`. Remove/edit operations are out of this feature's scope but the data model leaves room for them. Flat world-space normal → RGB, no lighting. Orbit + WASD camera. |
| VI. Device Policy | PASS (partial scope) | Device enumeration produces plain `DeviceInfo`; pure `evaluateDevices()` marks integrated/CPU and incapable discrete GPUs as not selectable with a reason; default pick = first selectable. The UI selector itself is out of scope; the GPU in use is shown. Unit tested. |
| VII. Dependency Discipline | PASS (see Complexity #3) | Only approved submodules (ImGuizmo and HIPRT not yet added — not needed). Vulkan SDK + `glslc` detected with a clear `FATAL_ERROR`. Shaders compiled at build time and embedded. HIPRT CMake option is introduced with the HIPRT backend feature; nothing here needs ROCm. |
| VIII. CPU-Logic Unit Testing | PASS | Catch2 tests for bounds/normalization, OBJ loader (fixture files), scene add, device evaluation, camera controller, stats averaging; test targets link no Vulkan/GLFW. |
| Tech stack & layout | PASS (see Complexity #1, #2) | GLFW, ImGui docking, glm with `GLM_FORCE_RADIANS` + `GLM_FORCE_DEPTH_ZERO_TO_ONE`, Vulkan-Hpp, VMA; camera input only while the viewport panel is hovered/focused. |

**Gate result**: PASS — three documented deviations below, none unjustified.

**Post-design re-check (after Phase 1)**: PASS. The contracts in [contracts/](contracts/) keep all
`vk::`/`Vk*` types inside `render/vulkan_common`, `render/vulkan_rt`, and `viewport/vulkan`;
`FrameView` is RGBA32F (`glm::vec4`) in every signature; `RenderResult::gpuTimeMs` is defined as the
trace dispatch only; the data model keeps vertex data unmodified. No new deviations appeared.

## Project Structure

### Documentation (this feature)

```text
specs/001-vulkan-rt-obj-viewer/
├── plan.md              # This file
├── research.md          # Phase 0 output
├── data-model.md        # Phase 1 output
├── quickstart.md        # Phase 1 output
├── contracts/           # Phase 1 output
│   ├── renderer.md
│   ├── viewport.md
│   ├── mesh-loader.md
│   └── ui.md
├── checklists/requirements.md
└── tasks.md             # Phase 2 output (/speckit-tasks, not created here)
```

### Source Code (repository root)

```text
CMakeLists.txt
CMakePresets.json                 # debug / release configure, build and test presets (Ninja)
                                  # top-level targets: format-check, tidy (quality gates)
.clang-format
.clang-tidy
.gitmodules
cmake/
├── Warnings.cmake                # project warning flags + -Werror
├── ThirdParty.cmake              # submodule targets as SYSTEM, warnings off
├── FindVulkanTools.cmake         # Vulkan SDK + glslc detection with actionable errors
└── EmbedSpirv.cmake              # GLSL → SPIR-V → generated .cpp (std::array<uint32_t>)
shaders/
├── rt_normals/
│   ├── rt_common.glsl            # shared RtFrameUniforms block + buffer_reference types
│   ├── raygen.rgen
│   ├── miss.rmiss
│   └── closest_hit.rchit
└── viewport/
    ├── present_frame.vert        # fullscreen triangle
    └── present_frame.frag        # reads frame buffer by address; sRGB compensation
src/
├── core/                         # Error, ErrorCode, logging helpers (no GPU types)
│   ├── error.hpp
│   └── log.hpp
├── scene/                        # pure CPU, unit tested
│   ├── mesh.hpp                  # Mesh, Aabb
│   ├── bounds.hpp/.cpp           # computeAabb, normalizationMatrix
│   ├── mesh_loader.hpp           # MeshLoader interface
│   ├── obj_mesh_loader.hpp/.cpp  # rapidobj-based implementation
│   ├── scene.hpp/.cpp            # Scene, SceneObject, ObjectId
│   └── camera.hpp/.cpp           # OrbitCamera, CameraController, CameraInput
├── render/                       # backend-neutral, no GPU types
│   ├── renderer.hpp              # Renderer interface, FrameView, RenderResult, CameraData
│   ├── device_info.hpp           # DeviceInfo, DeviceType, capability flags
│   ├── device_selection.hpp/.cpp # evaluateDevices, pickDefaultDevice
│   ├── render_stats.hpp/.cpp     # RollingStats (0.5 s window, 4 Hz refresh)
│   ├── vulkan_common/            # shared by Vulkan implementations only
│   │   ├── vulkan_instance.hpp   # opaque VulkanInstance handle (no Vk types)
│   │   ├── vulkan_instance.cpp
│   │   ├── vk_internal.hpp       # vk:: handle access, VMA, check/unwrap → std::expected (Vulkan dirs only)
│   │   ├── vk_device_query.cpp   # physical devices → DeviceInfo
│   │   └── vma_impl.cpp
│   └── vulkan_rt/
│       ├── vulkan_rt_renderer.hpp    # factory: createVulkanRtRenderer(...)
│       ├── vulkan_rt_renderer.cpp
│       ├── acceleration_structures.hpp/.cpp
│       ├── rt_pipeline.hpp/.cpp      # pipeline, SBT
│       └── frame_targets.hpp/.cpp    # output + readback buffers, uniform buffer, timestamps
├── viewport/
│   ├── viewport.hpp              # Viewport interface (no GPU types)
│   └── vulkan/
│       ├── vulkan_viewport.hpp   # factory: createVulkanViewport(...)
│       ├── vulkan_viewport.cpp   # device, swapchain, ImGui Vulkan backend
│       ├── swapchain.hpp/.cpp    # surface format choice
│       └── frame_presenter.hpp/.cpp # staging + RGBA32F frame buffers, ViewportUniforms,
│                                    # present_frame pipeline, ImGui draw callback
├── ui/
│   ├── main_window.hpp/.cpp      # dockspace, menu bar, Viewport + Stats panels
│   └── messages.hpp/.cpp         # error / status messages list
└── app/
    ├── main.cpp
    ├── application.hpp/.cpp      # main loop, state machine (Idle/Loading), wiring
    └── model_loading.hpp/.cpp    # file dialog + background load (std::jthread)
tests/
├── CMakeLists.txt
├── data/                         # cube.obj, quad_faces.obj, offset_huge.obj, empty.obj,
│                                 # bad_index.obj, missing_mtl.obj, point.obj, plane.obj
└── unit/
    ├── bounds_tests.cpp
    ├── obj_mesh_loader_tests.cpp
    ├── scene_tests.cpp
    ├── camera_tests.cpp
    ├── device_selection_tests.cpp
    └── render_stats_tests.cpp
third_party/                      # git submodules
├── glm/  imgui/ (docking)  glfw/  VulkanMemoryAllocator/
└── rapidobj/  nativefiledialog-extended/  Catch2/
```

**Structure Decision**: single CMake project following the constitution's `src/<module>` layout.
Libraries: `rtx_core`, `rtx_scene`, `rtx_render_api` (renderer.hpp, device selection, stats) are
pure CPU and are the only libraries the test executable links. `rtx_vulkan_common`,
`rtx_vulkan_rt`, `rtx_viewport_vulkan`, `rtx_ui` link Vulkan/GLFW/ImGui. `rtx-viewer` executable
links everything from `src/app`.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| #1 New module `src/render/vulkan_common/` (not in the constitution's layout list) whose internal header contains Vulkan types and is used by two implementation dirs (`render/vulkan_rt`, `viewport/vulkan`) | Constitution III demands exactly one `VkInstance` shared by the Viewport and every Vulkan renderer; the code that creates it and turns physical devices into `DeviceInfo` must live in one place. Its public header (`vulkan_instance.hpp`) is opaque, so shared code still sees no Vk types. The Vulkan ray query backend will reuse it. | Letting the Viewport own the instance would force the app to pass a `VkInstance` through shared code (violates II). Duplicating instance code per backend breaks "one instance per process". Removal plan: none needed; propose adding `render/vulkan_common` to the layout list in the next constitution PATCH. |
| #2 New module `src/core/` for `Error`/logging | Every module returns `std::expected<T, Error>`; the error type cannot live in `scene` or `render` without creating a wrong dependency direction. | Putting `Error` in `app` would make `scene` depend on `app`. Removal plan: list `core` in the layout in the same constitution PATCH. |
| #3 System packages not listed in VII: GTK3 dev headers (nativefiledialog-extended backend) and X11/Wayland dev headers (GLFW) | Required transitively by approved submodules; CMake detects them and fails with an install hint. | NFD portal backend still needs a new system dep (libdbus); a custom ImGui file browser is extra code the constitution already chose NFD to avoid. Removal plan: list these transitive packages in VII in the next constitution PATCH. |
