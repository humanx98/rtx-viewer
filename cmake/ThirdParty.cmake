# Third-party source dependencies are git submodules under third_party/ (constitution,
# Principle VII). They are built as SYSTEM with warnings suppressed; the project-wide warning
# level is never lowered for them. See third_party/CMakeLists.txt for the targets.

set(RTX_THIRD_PARTY_DIR "${CMAKE_SOURCE_DIR}/third_party")

set(_rtx_submodules
    glm
    imgui
    glfw
    VulkanMemoryAllocator
    rapidobj
    nativefiledialog-extended
    Catch2
    whisper.cpp
    miniaudio
)

set(_rtx_missing_submodules "")
foreach(_sub IN LISTS _rtx_submodules)
    if(NOT EXISTS "${RTX_THIRD_PARTY_DIR}/${_sub}/CMakeLists.txt"
       AND NOT EXISTS "${RTX_THIRD_PARTY_DIR}/${_sub}/imgui.h"
       AND NOT EXISTS "${RTX_THIRD_PARTY_DIR}/${_sub}/include")
        list(APPEND _rtx_missing_submodules "${_sub}")
    endif()
endforeach()

# HIPRT is needed only when the backend is built (cmake/FindHipRuntime.cmake).
if(RTX_HAVE_HIPRT AND NOT EXISTS "${RTX_THIRD_PARTY_DIR}/HIPRT/hiprt/hiprt.h.in")
    list(APPEND _rtx_missing_submodules "HIPRT")
endif()

if(_rtx_missing_submodules)
    list(JOIN _rtx_missing_submodules ", " _rtx_missing_text)
    message(FATAL_ERROR
        "Missing third-party submodules: ${_rtx_missing_text}\n"
        "Run:\n"
        "    git submodule update --init --recursive")
endif()

add_subdirectory("${RTX_THIRD_PARTY_DIR}" SYSTEM)

unset(_rtx_submodules)
unset(_rtx_missing_submodules)
