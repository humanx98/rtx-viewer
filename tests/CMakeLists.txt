# Catch2 unit tests for the CPU-side logic. They must run without a GPU, a display, or Vulkan
# runtime libraries, so this executable links only the CPU-only project libraries
# (constitution, Principle VIII).

include(Catch)

add_executable(rtx_unit_tests
    unit/bounds_tests.cpp
    unit/obj_mesh_loader_tests.cpp
    unit/scene_tests.cpp
    unit/transform_tests.cpp
    unit/scene_editor_tests.cpp
    unit/model_catalog_tests.cpp
    unit/operations_tests.cpp
    unit/commands_tests.cpp
    unit/camera_tests.cpp
    unit/device_selection_tests.cpp
    unit/render_stats_tests.cpp
    unit/render_pause_tests.cpp
    unit/backend_registry_tests.cpp
    unit/hiprt_support_tests.cpp
    unit/frame_path_tests.cpp
    unit/platform_tests.cpp
    unit/core_tests.cpp
    unit/child_process_tests.cpp
    unit/speech_tests.cpp
    unit/assistant_tests.cpp
    unit/language_tests.cpp
    unit/sentence_tests.cpp
    unit/mcp_tests.cpp
    unit/claude_tests.cpp
    unit/claude_chat_tests.cpp
    unit/operation_list_tests.cpp
    unit/viewer_control_tests.cpp
    unit/ui_tests.cpp
)
target_link_libraries(rtx_unit_tests PRIVATE
    rtx_core
    rtx_scene
    rtx_render_api
    rtx_hiprt_support
    rtx_speech
    rtx_language
    rtx_operations
    rtx_mcp
    rtx_claude
    rtx_assistant
    rtx_ui_logic
    Catch2::Catch2WithMain
)
# Stands in for Claude Code: needs neither an account nor the network.
add_executable(rtx_fake_claude fake_claude.cpp)
target_link_libraries(rtx_fake_claude PRIVATE rtx_project_options)
rtx_set_warnings(rtx_fake_claude)
add_dependencies(rtx_unit_tests rtx_fake_claude)

target_compile_definitions(rtx_unit_tests PRIVATE
    RTX_FAKE_CLAUDE="$<TARGET_FILE:rtx_fake_claude>"
    RTX_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    RTX_TEST_CMAKE="${CMAKE_COMMAND}")
rtx_set_warnings(rtx_unit_tests)
rtx_use_utf8_code_page(rtx_unit_tests)

catch_discover_tests(rtx_unit_tests)

# Frame comparison script self-test (developer tool; needs Python 3, skipped otherwise).
if(WIN32)
    # python3.exe may be the placeholder of the Microsoft Store, which is not an interpreter.
    find_package(Python3 QUIET COMPONENTS Interpreter)
else()
    find_program(Python3_EXECUTABLE NAMES python3)
endif()
if(Python3_EXECUTABLE)
    add_test(NAME compare_frames_selftest
        COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/compare_frames.py" --self-test)
else()
    message(STATUS "Python 3 not found: compare_frames_selftest skipped")
endif()

# Header isolation check: shared headers must not mention backend/window/UI types.
add_test(NAME header_isolation
    COMMAND "${CMAKE_COMMAND}"
        -DSOURCE_DIR="${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/isolation_check.cmake")
