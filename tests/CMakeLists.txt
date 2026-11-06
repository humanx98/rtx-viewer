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
)
target_link_libraries(rtx_unit_tests PRIVATE
    rtx_core
    rtx_scene
    rtx_render_api
    Catch2::Catch2WithMain
)
target_compile_definitions(rtx_unit_tests PRIVATE
    RTX_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
rtx_set_warnings(rtx_unit_tests)

catch_discover_tests(rtx_unit_tests)

# Header isolation check: shared headers must not mention backend/window/UI types.
add_test(NAME header_isolation
    COMMAND "${CMAKE_COMMAND}"
        -DSOURCE_DIR="${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/isolation_check.cmake")
