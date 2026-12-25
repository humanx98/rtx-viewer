# Project libraries. Layout follows the constitution: one library per module, and the CPU-only
# libraries (rtx_core, rtx_scene, rtx_render_api) are the only ones the unit tests link.

set(RTX_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(RTX_SHADER_DIR "${CMAKE_SOURCE_DIR}/shaders")

if(MSVC)
    # The exception model comes from rtx_platform_options.
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

# Suffix of the source files that exist once per platform (feature 006).
if(WIN32)
    set(RTX_PLATFORM windows)
    set(RTX_HANDLE_KIND win32)
else()
    set(RTX_PLATFORM linux)
    set(RTX_HANDLE_KIND fd)
endif()

# --- core (Error, logging, process information and native handles of the platform) -------------
add_library(rtx_core STATIC
    core/platform_${RTX_PLATFORM}.cpp
    core/child_process_${RTX_PLATFORM}.cpp
    core/local_socket_${RTX_PLATFORM}.cpp
    core/local_http.cpp
    core/json.cpp
    core/png.cpp
    core/sha256.cpp
    core/file_download.cpp
    core/compute_device.cpp
)
target_include_directories(rtx_core PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_core PUBLIC rtx_project_options)
if(WIN32)
    target_link_libraries(rtx_core PRIVATE ws2_32)
endif()
rtx_set_warnings(rtx_core)

# --- scene (pure CPU) -------------------------------------------------------------------------
add_library(rtx_scene STATIC
    scene/bounds.cpp
    scene/mesh_source.cpp
    scene/obj_mesh_loader.cpp
    scene/obj_parse_${RTX_PLATFORM}.cpp
    scene/scene.cpp
    scene/scene_editor.cpp
    scene/names.cpp
    scene/transform.cpp
    scene/model_catalog.cpp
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
    render/render_pause.cpp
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
    render/vulkan_common/external_handles_${RTX_HANDLE_KIND}.cpp
)
target_include_directories(rtx_vulkan_common PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_vulkan_common
    PUBLIC rtx_render_api Vulkan::Vulkan vma::vma)
if(WIN32)
    # Public: every user of vulkan.hpp must see the same dispatcher and structures.
    target_compile_definitions(rtx_vulkan_common PUBLIC VK_USE_PLATFORM_WIN32_KHR)
endif()
rtx_set_warnings(rtx_vulkan_common)
# The VMA implementation is third-party code: no warnings for that one file.
set_source_files_properties(render/vulkan_common/vma_impl.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")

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

# --- HIPRT backend (only with HIP; cmake/FindHipRuntime.cmake) --------------------------
if(RTX_HAVE_HIPRT)
    add_library(rtx_hiprt STATIC
        render/hiprt/hip_runtime.cpp
        render/hiprt/hiprt_renderer.cpp
        render/hiprt/hip_platform_${RTX_PLATFORM}.cpp
    )
    target_include_directories(rtx_hiprt PUBLIC "${RTX_SRC_DIR}")
    target_link_libraries(rtx_hiprt
        PUBLIC rtx_render_api rtx_hiprt_support rtx_scene
        PRIVATE hiprt::hiprt)
    target_compile_definitions(rtx_hiprt PRIVATE
        "RTX_HIP_LIB_DIR=\"${RTX_HIP_LIB_DIR}\""
        "RTX_HIP_LIBRARY=\"${RTX_HIP_LIBRARY}\""
        "RTX_HIPRTC_LIBRARY=\"${RTX_HIPRTC_LIBRARY}\"")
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

# --- speech interfaces and logic (pure CPU; no speech or audio library) -----------------------
add_library(rtx_speech STATIC
    speech/audio_clip.cpp
    speech/vocabulary.cpp
    speech/speech_model.cpp
)
target_include_directories(rtx_speech PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_speech PUBLIC rtx_core)
rtx_set_warnings(rtx_speech)

# --- speech recognition with whisper.cpp ------------------------------------------------------
add_library(rtx_speech_whisper STATIC speech/whisper/whisper_transcriber.cpp)
target_link_libraries(rtx_speech_whisper PUBLIC rtx_speech PRIVATE whisper::whisper)
rtx_set_warnings(rtx_speech_whisper)
# An exception of ggml can pass through whisper's C functions; otherwise MSVC may assume that it
# cannot and drop the handler.
set_target_properties(rtx_speech_whisper PROPERTIES RTX_C_FUNCTIONS_THROW ON)

# --- microphone with miniaudio ----------------------------------------------------------------
add_library(rtx_speech_miniaudio STATIC speech/miniaudio/microphone.cpp)
target_link_libraries(rtx_speech_miniaudio PUBLIC rtx_speech PRIVATE miniaudio::miniaudio)
rtx_set_warnings(rtx_speech_miniaudio)

# --- language model: files, protocol and the process of llama-server (no library of it) ---------
add_library(rtx_language STATIC
    language/language_file.cpp
    language/language_setup.cpp
    language/llama_server/protocol.cpp
    language/llama_server/llama_server.cpp
)
target_include_directories(rtx_language PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_language PUBLIC rtx_core)
rtx_set_warnings(rtx_language)

# --- scene operations (pure CPU; independent of who asks for them) ----------------------------
add_library(rtx_operations STATIC
    operations/scene_operations.cpp
    operations/settings.cpp
    operations/snapshot_file.cpp
)
target_include_directories(rtx_operations PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_operations PUBLIC rtx_scene rtx_render_api)
rtx_set_warnings(rtx_operations)

# --- MCP server: protocol, HTTP and the scene operations as tools (pure CPU) --------------------
add_library(rtx_mcp STATIC
    mcp/protocol.cpp
    mcp/server.cpp
    mcp/scene_tools.cpp
    mcp/external_access.cpp
)
rtx_embed_text(TARGET rtx_mcp FILE "${CMAKE_SOURCE_DIR}/prompts/scene_tools.txt"
    SYMBOL kSceneToolsPrompt NAMESPACE rtx::embedded)
target_include_directories(rtx_mcp PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_mcp PUBLIC rtx_core rtx_operations)
rtx_set_warnings(rtx_mcp)

# --- Claude Code of the user as a process: command line, output, login (no library of it) --------
add_library(rtx_claude STATIC
    claude/protocol.cpp
    claude/claude_code.cpp
)
rtx_embed_text(TARGET rtx_claude FILE "${CMAKE_SOURCE_DIR}/prompts/claude.txt"
    SYMBOL kClaudePrompt NAMESPACE rtx::embedded)
target_include_directories(rtx_claude PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_claude PUBLIC rtx_core)
rtx_set_warnings(rtx_claude)

# --- assistant (draft, history, text commands, voice control; pure CPU) -----------------------
add_library(rtx_assistant STATIC
    assistant/draft.cpp
    assistant/assistant.cpp
    assistant/commands.cpp
    assistant/replies.cpp
    assistant/command_chat.cpp
    assistant/simple_mode.cpp
    assistant/sentence_chat.cpp
    assistant/claude_chat.cpp
)
rtx_embed_text(TARGET rtx_assistant FILE "${CMAKE_SOURCE_DIR}/prompts/simple_mode.txt"
    SYMBOL kSimpleModePrompt NAMESPACE rtx::embedded)
rtx_embed_text(TARGET rtx_assistant FILE "${CMAKE_SOURCE_DIR}/prompts/simple_mode_schema.json"
    SYMBOL kSimpleModeSchema NAMESPACE rtx::embedded)
target_include_directories(rtx_assistant PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_assistant PUBLIC
    rtx_speech rtx_language rtx_operations rtx_mcp rtx_claude)
rtx_set_warnings(rtx_assistant)

# --- UI logic: what is where, messages, what the chat folds (pure CPU; no UI library) -----------
add_library(rtx_ui_logic STATIC
    ui/layout.cpp
    ui/messages.cpp
    ui/chat_view.cpp
)
target_include_directories(rtx_ui_logic PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_ui_logic PUBLIC rtx_assistant)
rtx_set_warnings(rtx_ui_logic)

# --- UI drawn with Dear ImGui -------------------------------------------------------------------
add_library(rtx_ui STATIC
    ui/imgui/theme.cpp
    ui/imgui/widgets.cpp
    ui/imgui/chat_panel.cpp
    ui/imgui/controls_panel.cpp
    ui/imgui/voice_section.cpp
    ui/imgui/main_window.cpp
)
target_compile_definitions(rtx_ui PRIVATE
    "RTX_UI_FONT_FILE=\"${RTX_THIRD_PARTY_DIR}/imgui/misc/fonts/Roboto-Medium.ttf\"")
target_include_directories(rtx_ui PUBLIC "${RTX_SRC_DIR}")
target_link_libraries(rtx_ui
    PUBLIC rtx_scene rtx_render_api rtx_ui_logic
    PRIVATE imgui::imgui)
rtx_set_warnings(rtx_ui)

# --- application ------------------------------------------------------------------------------
add_executable(rtx-viewer
    app/main.cpp
    app/application.cpp
    app/assistant_setup.cpp
    app/scene_setup.cpp
    app/viewer_port.cpp
    app/model_loading.cpp
    app/backends.cpp
    app/frame_path.cpp
)
target_include_directories(rtx-viewer PRIVATE "${RTX_SRC_DIR}")
target_link_libraries(rtx-viewer PRIVATE
    rtx_core rtx_scene rtx_render_api rtx_vulkan_common rtx_vulkan_rt rtx_vulkan_rq
    rtx_viewport_vulkan rtx_ui rtx_operations rtx_assistant rtx_speech_whisper rtx_speech_miniaudio nfd glfw)
# The viewer runs from its build tree: the files the user edits and the speech models are in the
# repository folder and shared by all builds.
target_compile_definitions(rtx-viewer PRIVATE "RTX_PROJECT_DIR=\"${CMAKE_SOURCE_DIR}\"")
if(RTX_HAVE_HIPRT)
    target_link_libraries(rtx-viewer PRIVATE rtx_hiprt)
    # Lets a bare dlopen("libamdhip64.so") from the executable find the HIP runtime too.
    set_property(TARGET rtx-viewer APPEND PROPERTY BUILD_RPATH "${RTX_HIP_LIB_DIR}")
endif()
rtx_set_warnings(rtx-viewer)
rtx_use_utf8_code_page(rtx-viewer)
