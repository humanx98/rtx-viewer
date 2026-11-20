# Catch2 unit tests for the CPU-side logic. They must run without a GPU, a display, or Vulkan
# runtime libraries, so this executable links only the CPU-only project libraries
# (constitution, Principle VIII).

include(Catch)

add_executable(rtx_unit_tests
    unit/bounds_tests.cpp
    unit/obj_mesh_loader_tests.cpp
    unit/scene_tests.cpp
    unit/camera_tests.cpp
    unit/device_selection_tests.cpp
    unit/render_stats_tests.cpp
    unit/backend_registry_tests.cpp
    unit/hiprt_support_tests.cpp
    unit/frame_path_tests.cpp
)
target_link_libraries(rtx_unit_tests PRIVATE
    rtx_core
    rtx_scene
    rtx_render_api
    rtx_hiprt_support
    Catch2::Catch2WithMain
)
target_compile_definitions(rtx_unit_tests PRIVATE
    RTX_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
rtx_set_warnings(rtx_unit_tests)

catch_discover_tests(rtx_unit_tests)

# Frame comparison script self-test (developer tool; needs python3, skipped otherwise).
find_program(Python3_EXECUTABLE NAMES python3)
if(Python3_EXECUTABLE)
    add_test(NAME compare_frames_selftest
        COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/compare_frames.py" --self-test)
else()
    message(STATUS "python3 not found: compare_frames_selftest skipped")
endif()

# Header isolation check: shared headers must not mention backend/window/UI types.
add_test(NAME header_isolation
    COMMAND "${CMAKE_COMMAND}"
        -DSOURCE_DIR="${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/isolation_check.cmake")
