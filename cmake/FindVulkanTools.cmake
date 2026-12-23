# Detects the Vulkan SDK (headers, loader, glslc) and the system packages that the approved
# submodules need. Every missing piece fails configuration with an actionable message
# (constitution, Principle VII).

find_package(Vulkan 1.3 COMPONENTS glslc)

if(NOT Vulkan_FOUND AND WIN32)
    message(FATAL_ERROR
        "Vulkan SDK (headers + loader) not found.\n"
        "Install the LunarG Vulkan SDK for Windows (https://vulkan.lunarg.com) and open a new\n"
        "prompt, so that the VULKAN_SDK environment variable points at the SDK directory.")
elseif(NOT Vulkan_FOUND)
    message(FATAL_ERROR
        "Vulkan SDK (headers + loader) not found.\n"
        "Install the LunarG Vulkan SDK and set it up for this shell, e.g.\n"
        "    source <sdk-root>/<version>/setup-env.sh\n"
        "so that the VULKAN_SDK environment variable points at <version>/x86_64,\n"
        "or install the system packages: libvulkan-dev vulkan-headers.")
endif()

if(WIN32 AND NOT Vulkan_GLSLC_EXECUTABLE)
    message(FATAL_ERROR
        "glslc (GLSL to SPIR-V compiler) not found.\n"
        "It ships with the LunarG Vulkan SDK as Bin/glslc.exe: reinstall the SDK. Shaders are\n"
        "compiled at build time; runtime shader compilation is not permitted.")
elseif(NOT Vulkan_glslc_FOUND OR NOT Vulkan_GLSLC_EXECUTABLE)
    message(FATAL_ERROR
        "glslc (GLSL to SPIR-V compiler) not found.\n"
        "It ships with the LunarG Vulkan SDK (source <sdk>/setup-env.sh) or install the\n"
        "package 'shaderc' / 'glslc'. Shaders are compiled at build time; runtime shader\n"
        "compilation is not permitted.")
endif()

# whisper.cpp needs the SPIR-V headers with their CMake package.
if(DEFINED ENV{VULKAN_SDK})
    list(APPEND CMAKE_PREFIX_PATH "$ENV{VULKAN_SDK}")
endif()
find_package(SPIRV-Headers CONFIG QUIET)
if(NOT SPIRV-Headers_FOUND AND WIN32)
    message(FATAL_ERROR
        "SPIR-V headers (SPIRV-HeadersConfig.cmake) not found.\n"
        "They ship with the LunarG Vulkan SDK: reinstall the SDK.")
elseif(NOT SPIRV-Headers_FOUND)
    message(FATAL_ERROR
        "SPIR-V headers (SPIRV-HeadersConfig.cmake) not found.\n"
        "They ship with the LunarG Vulkan SDK (source <sdk>/setup-env.sh), or install the\n"
        "package 'spirv-headers'.")
endif()

message(STATUS "Vulkan headers: ${Vulkan_INCLUDE_DIRS}")
message(STATUS "glslc: ${Vulkan_GLSLC_EXECUTABLE}")

# The remaining packages are needed on Linux only; the Windows SDK comes with MSVC.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    return()
endif()

find_package(PkgConfig REQUIRED)

# pkg-config name | Ubuntu package hint
set(_rtx_required_pkgs
    "gtk+-3.0|libgtk-3-dev (needed by nativefiledialog-extended)"
    "wayland-client|libwayland-dev (needed by GLFW)"
    "wayland-cursor|libwayland-dev (needed by GLFW)"
    "wayland-egl|libwayland-dev (needed by GLFW)"
    "xkbcommon|libxkbcommon-dev (needed by GLFW)"
    "x11|xorg-dev (needed by GLFW)"
    "xrandr|xorg-dev (needed by GLFW)"
    "xinerama|xorg-dev (needed by GLFW)"
    "xcursor|xorg-dev (needed by GLFW)"
    "xi|xorg-dev (needed by GLFW)"
)

set(_rtx_missing "")
foreach(_entry IN LISTS _rtx_required_pkgs)
    string(REPLACE "|" ";" _entry "${_entry}")
    list(GET _entry 0 _pkg)
    list(GET _entry 1 _hint)
    string(MAKE_C_IDENTIFIER "${_pkg}" _var)
    pkg_check_modules(RTX_${_var} QUIET "${_pkg}")
    if(NOT RTX_${_var}_FOUND)
        list(APPEND _rtx_missing "  ${_pkg}  ->  ${_hint}")
    endif()
endforeach()

if(_rtx_missing)
    list(JOIN _rtx_missing "\n" _rtx_missing_text)
    message(FATAL_ERROR
        "Missing system development packages:\n${_rtx_missing_text}\n"
        "On Ubuntu/Debian run:\n"
        "    sudo apt install pkg-config libgtk-3-dev xorg-dev libwayland-dev libxkbcommon-dev")
endif()

unset(_rtx_required_pkgs)
unset(_rtx_missing)
