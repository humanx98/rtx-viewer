cmake_minimum_required(VERSION 3.28)

project(rtx-viewer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(Toolchain)
include(Warnings)
include(FindVulkanTools)
include(FindHipRuntime)
include(EmbedSpirv)
include(EmbedText)
include(ThirdParty)
include(QualityGates)

# Compile options shared by every project target (third_party is exempt).
add_library(rtx_project_options INTERFACE)
target_compile_features(rtx_project_options INTERFACE cxx_std_23)
target_link_libraries(rtx_project_options INTERFACE rtx_platform_options)
target_compile_definitions(rtx_project_options INTERFACE
    GLM_FORCE_RADIANS
    GLM_FORCE_DEPTH_ZERO_TO_ONE
    GLM_ENABLE_EXPERIMENTAL
    GLFW_INCLUDE_NONE
    VULKAN_HPP_NO_EXCEPTIONS
    VULKAN_HPP_NO_SMART_HANDLE
    VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1
)
target_compile_definitions(rtx_project_options INTERFACE
    $<$<CONFIG:Debug>:RTX_DEBUG_BUILD=1>
)

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)
