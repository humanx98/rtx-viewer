# Submodule targets. This directory is added with SYSTEM from cmake/ThirdParty.cmake and all
# warnings are suppressed here (directory scope only).

if(MSVC)
    add_compile_options(/w /utf-8)
else()
    add_compile_options(-w)
endif()

find_package(Threads REQUIRED)

# --- glm (header-only) ------------------------------------------------------------------------
add_library(rtx_glm INTERFACE)
target_include_directories(rtx_glm SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/glm")
add_library(glm::glm ALIAS rtx_glm)

# --- GLFW -------------------------------------------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(GLFW_BUILD_WAYLAND ON CACHE BOOL "" FORCE)
    set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(glfw)

# --- VulkanMemoryAllocator (header-only; implementation in src/render/vulkan_common) ----------
add_library(rtx_vma INTERFACE)
target_include_directories(rtx_vma SYSTEM INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/VulkanMemoryAllocator/include")
target_compile_definitions(rtx_vma INTERFACE
    VMA_STATIC_VULKAN_FUNCTIONS=0
    VMA_DYNAMIC_VULKAN_FUNCTIONS=1)
target_link_libraries(rtx_vma INTERFACE Vulkan::Headers)
add_library(vma::vma ALIAS rtx_vma)

# --- rapidobj (header-only) -------------------------------------------------------------------
add_library(rtx_rapidobj INTERFACE)
target_include_directories(rtx_rapidobj SYSTEM INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/rapidobj/include")
target_link_libraries(rtx_rapidobj INTERFACE Threads::Threads)
add_library(rapidobj::rapidobj ALIAS rtx_rapidobj)

# --- nativefiledialog-extended (Linux: GTK3 backend, Windows: system dialogs) -----------------
set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_SDL2_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_PORTAL OFF CACHE BOOL "" FORCE)
set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(nativefiledialog-extended)

# --- Dear ImGui (docking) with GLFW + Vulkan backends -----------------------------------------
set(_imgui_dir "${CMAKE_CURRENT_SOURCE_DIR}/imgui")
add_library(rtx_imgui STATIC
    "${_imgui_dir}/imgui.cpp"
    "${_imgui_dir}/misc/cpp/imgui_stdlib.cpp"
    "${_imgui_dir}/imgui_demo.cpp"
    "${_imgui_dir}/imgui_draw.cpp"
    "${_imgui_dir}/imgui_tables.cpp"
    "${_imgui_dir}/imgui_widgets.cpp"
    "${_imgui_dir}/backends/imgui_impl_glfw.cpp"
    "${_imgui_dir}/backends/imgui_impl_vulkan.cpp"
)
target_include_directories(rtx_imgui SYSTEM PUBLIC "${_imgui_dir}" "${_imgui_dir}/backends")
target_compile_definitions(rtx_imgui PUBLIC
    IMGUI_IMPL_VULKAN_NO_PROTOTYPES
    IMGUI_DEFINE_MATH_OPERATORS
    GLFW_INCLUDE_NONE)
target_compile_features(rtx_imgui PUBLIC cxx_std_17)
target_link_libraries(rtx_imgui PUBLIC glfw Vulkan::Headers)
add_library(imgui::imgui ALIAS rtx_imgui)

# --- HIPRT 3.2.0 with its bundled Orochi + hipew loader (feature 004, research R1) ----------
# Built from the submodule sources as one static library (HIPRT's own CMake forces global
# settings and builds a shared library plus tests). hiprt.h / hiprtew.h are generated from the
# .in templates exactly as HIPRT's write_version_info() does.
if(RTX_HAVE_HIPRT)
    set(_hiprt_dir "${CMAKE_CURRENT_SOURCE_DIR}/HIPRT")
    set(_hiprt_gen "${CMAKE_BINARY_DIR}/generated/hiprt")
    file(STRINGS "${_hiprt_dir}/version.txt" _hiprt_version_lines)
    list(GET _hiprt_version_lines 0 _hiprt_major)
    list(GET _hiprt_version_lines 1 _hiprt_minor)
    list(GET _hiprt_version_lines 2 _hiprt_patch)
    list(GET _hiprt_version_lines 3 _hiprt_hash)
    math(EXPR _hiprt_api_version "${_hiprt_major} * 1000 + ${_hiprt_minor}")
    string(LENGTH "${_hiprt_api_version}" _len)
    set(_hiprt_version_str "${_hiprt_api_version}")
    while(_len LESS 5)
        set(_hiprt_version_str "0${_hiprt_version_str}")
        math(EXPR _len "${_len} + 1")
    endwhile()
    foreach(_header hiprt.h hiprtew.h)
        file(READ "${_hiprt_dir}/hiprt/${_header}.in" _content)
        string(REPLACE "@HIPRT_MAJOR_VERSION@" "${_hiprt_major}" _content "${_content}")
        string(REPLACE "@HIPRT_MINOR_VERSION@" "${_hiprt_minor}" _content "${_content}")
        string(REPLACE "@HIPRT_PATCH_VERSION@" "${_hiprt_patch}" _content "${_content}")
        string(REPLACE "@HIPRT_HASH_VERSION@" "0x${_hiprt_hash}" _content "${_content}")
        string(REPLACE "@HIPRT_VERSION_STR@" "\"${_hiprt_version_str}\"" _content "${_content}")
        string(REPLACE "@HIPRT_API_VERSION@" "${_hiprt_api_version}" _content "${_content}")
        string(REPLACE "@HIP_VERSION_STR@" "\"${RTX_HIP_VERSION_STR}\"" _content "${_content}")
        file(CONFIGURE OUTPUT "${_hiprt_gen}/hiprt/${_header}" CONTENT "${_content}" @ONLY)
    endforeach()
    set(RTX_HIPRT_VERSION_STR "${_hiprt_version_str}" CACHE INTERNAL "HIPRT version string")

    file(GLOB_RECURSE _hiprt_sources "${_hiprt_dir}/hiprt/*.cpp")
    list(FILTER _hiprt_sources EXCLUDE REGEX "hiprt/bitcodes/.*")
    file(GLOB _orochi_sources
        "${_hiprt_dir}/contrib/Orochi/Orochi/*.cpp"
        "${_hiprt_dir}/contrib/Orochi/contrib/hipew/src/*.cpp"
        "${_hiprt_dir}/contrib/Orochi/ParallelPrimitives/*.cpp")
    add_library(rtx_hiprt_lib STATIC ${_hiprt_sources} ${_orochi_sources})
    target_compile_features(rtx_hiprt_lib PUBLIC cxx_std_17)
    # Same defines as HIPRT's own library build (hiprt_vec.h declares the host vector types
    # under HIPRT_EXPORTS); HIPRT_STATIC_LIBRARY makes HIPRT_API empty.
    target_compile_definitions(rtx_hiprt_lib PUBLIC
        HIPRT_STATIC_LIBRARY
        HIPRT_EXPORTS
        HIPRT_PUBLIC_REPO
        __USE_HIP__
        "HIPRT_ROOT_DIRECTORY=\"${_hiprt_dir}\"")
    target_include_directories(rtx_hiprt_lib SYSTEM PUBLIC
        "${_hiprt_gen}"
        "${_hiprt_dir}"
        "${_hiprt_dir}/contrib/Orochi")
    target_link_libraries(rtx_hiprt_lib PUBLIC ${CMAKE_DL_LIBS} Threads::Threads)
    if(WIN32)
        # As in HIPRT's own build; hipew reads the version resource of the HIP library.
        target_compile_definitions(rtx_hiprt_lib PRIVATE __WINDOWS__ NOMINMAX)
        target_compile_options(rtx_hiprt_lib PRIVATE /Zc:__cplusplus)
        target_link_libraries(rtx_hiprt_lib PUBLIC version)
    endif()
    add_library(hiprt::hiprt ALIAS rtx_hiprt_lib)
endif()

# --- whisper.cpp with ggml (feature 008, research R1) -----------------------------------------
# Shared libraries: ggml compiles Vulkan-Hpp with other settings than this project, and the two
# must not meet in one binary. They are placed next to the viewer.
block()
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)  # option() respects the variables below
    set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)  # CMAKE_MSVC_RUNTIME_LIBRARY is respected
    set(CMAKE_CXX_STANDARD 17)
    set(BUILD_SHARED_LIBS ON)
    set(WHISPER_BUILD_IS_DEV OFF)
    set(WHISPER_BUILD_TESTS OFF)
    set(WHISPER_BUILD_EXAMPLES OFF)
    set(WHISPER_ALL_WARNINGS OFF)
    set(GGML_VULKAN ON)
    set(GGML_OPENMP OFF)
    set(GGML_CCACHE OFF)
    # A fixed instruction set (x64 with AVX2) instead of the one of the build machine. The detection
    # of ggml also fails with optimised debug flags: it reported AVX-512 on a CPU without it.
    set(GGML_NATIVE OFF)
    foreach(_set IN ITEMS SSE42 AVX AVX2 BMI2 FMA F16C)
        set(GGML_${_set} ON)
    endforeach()
    # Optimised in debug builds too: the CPU backend is unusably slow otherwise.
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
        set(CMAKE_C_FLAGS_DEBUG "/O2 /DNDEBUG")
        set(CMAKE_CXX_FLAGS_DEBUG "/O2 /DNDEBUG")
    else()
        set(CMAKE_C_FLAGS_DEBUG "-O3 -DNDEBUG")
        set(CMAKE_CXX_FLAGS_DEBUG "-O3 -DNDEBUG")
    endif()
    add_subdirectory(whisper.cpp EXCLUDE_FROM_ALL)
endblock()
set_target_properties(whisper ggml ggml-base ggml-cpu ggml-vulkan PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")
if(MSVC)
    target_compile_options(whisper PRIVATE /wd4244)  # reported inside standard headers despite /w
endif()
add_library(rtx_whisper INTERFACE)
target_link_libraries(rtx_whisper INTERFACE whisper ggml)
add_library(whisper::whisper ALIAS rtx_whisper)

# --- miniaudio (microphone capture; loads the audio system of the platform at run time) -------
add_library(rtx_miniaudio STATIC "${CMAKE_CURRENT_SOURCE_DIR}/miniaudio/miniaudio.c")
target_include_directories(rtx_miniaudio SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/miniaudio")
target_compile_definitions(rtx_miniaudio PUBLIC MA_NO_ENCODING MA_NO_GENERATION MA_NO_ENGINE)
target_link_libraries(rtx_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX)
    target_link_libraries(rtx_miniaudio PUBLIC m)
endif()
add_library(miniaudio::miniaudio ALIAS rtx_miniaudio)

# --- Catch2 v3 --------------------------------------------------------------------------------
set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
add_subdirectory(Catch2)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/Catch2/extras")
set(CMAKE_MODULE_PATH "${CMAKE_MODULE_PATH}" PARENT_SCOPE)
