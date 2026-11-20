# Project libraries. Layout follows the constitution: one library per module, and the CPU-only
# libraries (rtx_core, rtx_scene, rtx_render_api) are the only ones the unit tests link.

set(RTX_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(RTX_SHADER_DIR "${CMAKE_SOURCE_DIR}/shaders")

# --- core (header-only: Error, logging) -------------------------------------------------------
add_library(rtx_core INTERFACE)
target_include_directories(rtx_core INTERFACE "${RTX_SRC_DIR}")
target_link_libraries(rtx_core INTERFACE rtx_project_options)

# --- scene (pure CPU) -------------------------------------------------------------------------
add_library(rtx_scene STATIC
    scene/bounds.cpp
    scene/obj_mesh_loader.cpp
    scene/scene.cpp
    scene/camera.cpp
)
target_include_directories(rtx_scene PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_scene
    PUBLIC rtx_core glm::glm
    PRIVATE rapidobj::rapidobj)
rtx_set_warnings(rtx_scene)

# --- render API (backend-neutral, pure CPU) ---------------------------------------------------
add_library(rtx_render_api STATIC
    render/device_selection.cpp
    render/render_stats.cpp
    render/backend_registry.cpp
    render/frame_path.cpp
)
target_include_directories(rtx_render_api PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_render_api PUBLIC rtx_core rtx_scene glm::glm)
if(RTX_HAVE_HIPRT)
    target_compile_definitions(rtx_render_api PUBLIC RTX_HAVE_HIPRT=1)
endif()
rtx_set_warnings(rtx_render_api)

# --- HIPRT support (pure CPU helpers of the HIPRT backend; always built, unit tested) --------
add_library(rtx_hiprt_support STATIC
    render/hiprt/support.cpp
)
target_include_directories(rtx_hiprt_support PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_hiprt_support PUBLIC rtx_render_api glm::glm)
rtx_set_warnings(rtx_hiprt_support)

# --- Vulkan common (single VkInstance, device query, VMA implementation) ----------------------
add_library(rtx_vulkan_common STATIC
    render/vulkan_common/vulkan_instance.cpp
    render/vulkan_common/vk_device_query.cpp
    render/vulkan_common/vma_impl.cpp
    render/vulkan_common/vulkan_device.cpp
    render/vulkan_common/scene_accel.cpp
    render/vulkan_common/frame_targets.cpp
    render/vulkan_common/vulkan_renderer_base.cpp
    render/vulkan_common/imported_frame.cpp
)
target_include_directories(rtx_vulkan_common PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_vulkan_common
    PUBLIC rtx_render_api Vulkan::Vulkan vma::vma)
rtx_set_warnings(rtx_vulkan_common)
# The VMA implementation is third-party code: no warnings for that one file.
set_source_files_properties(render/vulkan_common/vma_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")

# --- Vulkan ray tracing pipeline backend ------------------------------------------------------
add_library(rtx_vulkan_rt STATIC
    render/vulkan_rt/vulkan_rt_renderer.cpp
    render/vulkan_rt/rt_pipeline.cpp
)
target_include_directories(rtx_vulkan_rt PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_vulkan_rt PUBLIC rtx_vulkan_common rtx_scene)
rtx_embed_shaders(TARGET rtx_vulkan_rt
    SHADERS
        "${RTX_SHADER_DIR}/rt_normals/raygen.rgen"
        "${RTX_SHADER_DIR}/rt_normals/miss.rmiss"
        "${RTX_SHADER_DIR}/rt_normals/closest_hit.rchit"
    INCLUDE_DIRS "${RTX_SHADER_DIR}/common"
)
rtx_set_warnings(rtx_vulkan_rt)

# --- Vulkan ray query backend -----------------------------------------------------------------
add_library(rtx_vulkan_rq STATIC
    render/vulkan_rq/vulkan_rq_renderer.cpp
    render/vulkan_rq/rq_pipeline.cpp
)
target_include_directories(rtx_vulkan_rq PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_vulkan_rq PUBLIC rtx_vulkan_common rtx_scene)
rtx_embed_shaders(TARGET rtx_vulkan_rq
    SHADERS "${RTX_SHADER_DIR}/rq_normals/normals.comp"
    INCLUDE_DIRS "${RTX_SHADER_DIR}/common"
)
rtx_set_warnings(rtx_vulkan_rq)

# --- HIPRT backend (only with ROCm/HIP; cmake/FindHipRuntime.cmake) --------------------------
if(RTX_HAVE_HIPRT)
    add_library(rtx_hiprt STATIC
        render/hiprt/hip_runtime.cpp
        render/hiprt/hiprt_renderer.cpp
    )
    target_include_directories(rtx_hiprt PUBLIC "${RTX_SRC_DIR}")
    target_link_libraries(rtx_hiprt
        PUBLIC rtx_render_api rtx_hiprt_support rtx_scene
        PRIVATE hiprt::hiprt)
    target_compile_definitions(rtx_hiprt PRIVATE "RTX_HIP_LIB_DIR=\"${RTX_HIP_LIB_DIR}\"")
    rtx_embed_text(TARGET rtx_hiprt FILE "${CMAKE_SOURCE_DIR}/kernels/hiprt/normals.h"
        SYMBOL kNormalsKernelSource NAMESPACE rtx::render::hiprt)
    rtx_set_warnings(rtx_hiprt)
endif()

# --- Vulkan viewport (GLFW window, swapchain, ImGui, frame presenter) -------------------------
add_library(rtx_viewport_vulkan STATIC
    viewport/vulkan/vulkan_viewport.cpp
    viewport/vulkan/swapchain.cpp
    viewport/vulkan/frame_presenter.cpp
    viewport/vulkan/present_device.cpp
    viewport/vulkan/shared_frame.cpp
)
target_include_directories(rtx_viewport_vulkan PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_viewport_vulkan
    PUBLIC rtx_vulkan_common
    PRIVATE imgui::imgui glfw)
rtx_embed_shaders(TARGET rtx_viewport_vulkan SHADERS
    "${RTX_SHADER_DIR}/viewport/present_frame.vert"
    "${RTX_SHADER_DIR}/viewport/present_frame.frag"
)
rtx_set_warnings(rtx_viewport_vulkan)

# --- UI (Dear ImGui panels) -------------------------------------------------------------------
add_library(rtx_ui STATIC
    ui/main_window.cpp
    ui/messages.cpp
)
target_include_directories(rtx_ui PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_ui
    PUBLIC rtx_scene rtx_render_api
    PRIVATE imgui::imgui)
rtx_set_warnings(rtx_ui)

# --- application ------------------------------------------------------------------------------
add_executable(rtx-viewer
    app/main.cpp
    app/application.cpp
    app/model_loading.cpp
    app/backends.cpp
    app/frame_path.cpp
)
target_include_directories(rtx-viewer PRIVATE "${RTX_SRC_DIR}")
target_link_libraries(rtx-viewer PRIVATE
    rtx_core rtx_scene rtx_render_api rtx_vulkan_common rtx_vulkan_rt rtx_vulkan_rq
    rtx_viewport_vulkan rtx_ui nfd glfw)
if(RTX_HAVE_HIPRT)
    target_link_libraries(rtx-viewer PRIVATE rtx_hiprt)
    # Lets a bare dlopen("libamdhip64.so") from the executable find the HIP runtime too.
    set_property(TARGET rtx-viewer APPEND PROPERTY BUILD_RPATH "${RTX_HIP_LIB_DIR}")
endif()
rtx_set_warnings(rtx-viewer)
