# Submodule targets. This directory is added with SYSTEM from cmake/ThirdParty.cmake and all
# warnings are suppressed here (directory scope only).

add_compile_options(-w)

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
set(GLFW_BUILD_WAYLAND ON CACHE BOOL "" FORCE)
set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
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

# --- nativefiledialog-extended (GTK3 backend) -------------------------------------------------
set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_SDL2_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_PORTAL OFF CACHE BOOL "" FORCE)
set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(nativefiledialog-extended)

# --- Dear ImGui (docking) with GLFW + Vulkan backends -----------------------------------------
set(_imgui_dir "${CMAKE_CURRENT_SOURCE_DIR}/imgui")
add_library(rtx_imgui STATIC
    "${_imgui_dir}/imgui.cpp"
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

# --- Catch2 v3 --------------------------------------------------------------------------------
set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
add_subdirectory(Catch2)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/Catch2/extras")
set(CMAKE_MODULE_PATH "${CMAKE_MODULE_PATH}" PARENT_SCOPE)
