# Header isolation check (constitution, Principles II and III; research R3).
#
# Usage: cmake -DSOURCE_DIR=<repo root> -P isolation_check.cmake
#
# Fails when a shared header mentions a backend, window-system or UI-library type, or when
# vk::raii / vk::Unique* smart handles appear anywhere under src/.

if(NOT DEFINED SOURCE_DIR)
    message(FATAL_ERROR "SOURCE_DIR is required")
endif()

set(_src "${SOURCE_DIR}/src")

# Headers that must stay free of Vulkan / VMA / GLFW / ImGui types.
file(GLOB _shared_headers
    "${_src}/core/*.hpp"
    "${_src}/scene/*.hpp"
    "${_src}/render/*.hpp"
    "${_src}/render/vulkan_common/vulkan_instance.hpp"
    "${_src}/render/vulkan_rt/vulkan_rt_renderer.hpp"
    "${_src}/render/vulkan_rq/vulkan_rq_renderer.hpp"
    "${_src}/render/hiprt/hiprt_renderer.hpp"
    "${_src}/render/hiprt/support.hpp"
    "${_src}/viewport/viewport.hpp"
    "${_src}/viewport/vulkan/vulkan_viewport.hpp"
    "${_src}/speech/*.hpp"
    "${_src}/speech/whisper/*.hpp"
    "${_src}/speech/miniaudio/*.hpp"
    "${_src}/language/*.hpp"
    "${_src}/language/llama_server/*.hpp"
    "${_src}/operations/*.hpp"
    "${_src}/mcp/*.hpp"
    "${_src}/claude/*.hpp"
    "${_src}/assistant/*.hpp"
    "${_src}/ui/*.hpp"
    "${_src}/ui/imgui/*.hpp"
    "${_src}/app/*.hpp"
)

set(_forbidden_patterns
    "vulkan\\.h"
    "vulkan\\.hpp"
    "vk::"
    "Vk[A-Z]"
    "VmaAllocation"
    "VmaAllocator"
    "GLFW"
    "ImGui"
    "ImDraw"
    "ImVec"
    "hip[A-Z]"
    "hiprt[A-Z]"
    "oro[A-Z]"
    "hip_runtime"
    "hiprt\\.h"
    "Orochi"
    "whisper_[a-z]+[ (*]"
    "whisper\\.h"
    "ggml[_.]"
    "ma_[a-z]"
    "miniaudio\\.h"
)

# Comments may mention these names; only code counts.
function(_rtx_strip_comments content out_var)
    string(REGEX REPLACE "//[^\n]*" "" content "${content}")
    string(REGEX REPLACE "/\\*[^*]*\\*+([^/*][^*]*\\*+)*/" "" content "${content}")
    set(${out_var} "${content}" PARENT_SCOPE)
endfunction()

set(_failures "")
foreach(_header IN LISTS _shared_headers)
    file(READ "${_header}" _content)
    _rtx_strip_comments("${_content}" _content)
    foreach(_pattern IN LISTS _forbidden_patterns)
        string(REGEX MATCH "${_pattern}" _hit "${_content}")
        if(_hit)
            file(RELATIVE_PATH _rel "${SOURCE_DIR}" "${_header}")
            list(APPEND _failures "${_rel}: contains '${_hit}' (pattern ${_pattern})")
        endif()
    endforeach()
endforeach()

# Smart handles are not allowed anywhere in project code.
file(GLOB_RECURSE _all_sources "${_src}/*.hpp" "${_src}/*.cpp")
foreach(_file IN LISTS _all_sources)
    file(READ "${_file}" _content)
    _rtx_strip_comments("${_content}" _content)
    foreach(_pattern "vk::raii" "vk::Unique" "vulkan_raii\\.hpp")
        string(REGEX MATCH "${_pattern}" _hit "${_content}")
        if(_hit)
            file(RELATIVE_PATH _rel "${SOURCE_DIR}" "${_file}")
            list(APPEND _failures "${_rel}: uses '${_hit}' (plain vk:: handles only)")
        endif()
    endforeach()
endforeach()

if(_failures)
    list(JOIN _failures "\n  " _text)
    message(FATAL_ERROR "Header isolation check failed:\n  ${_text}")
endif()

list(LENGTH _shared_headers _count)
message(STATUS "Header isolation check passed (${_count} shared headers)")
