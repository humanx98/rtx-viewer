# Compiler check and compile options that depend on the platform (constitution, Principle I;
# feature 006, research R1 and R3).
#
# rtx_platform_options: options and definitions shared by every project target.

add_library(rtx_platform_options INTERFACE)

if(WIN32)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC"
       OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.50
       OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        math(EXPR _rtx_bits "${CMAKE_SIZEOF_VOID_P} * 8")
        message(FATAL_ERROR
            "Windows builds need MSVC 19.50 or newer (Visual Studio 2026) for x64; found "
            "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}, ${_rtx_bits} bit "
            "(${CMAKE_CXX_COMPILER}).\n"
            "Install the workload \"Desktop development with C++\", delete this build directory and "
            "configure again from\n"
            "    x64 Native Tools Command Prompt for VS\n"
            "or, in PowerShell, after\n"
            "    & \"<Visual Studio>\\Common7\\Tools\\Launch-VsDevShell.ps1\" -Arch amd64")
    endif()

    # Source and execution character set UTF-8; standard conforming mode. Targets that catch C++
    # exceptions coming through C functions set the property RTX_C_FUNCTIONS_THROW.
    target_compile_options(rtx_platform_options INTERFACE
        /utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor
        $<IF:$<BOOL:$<TARGET_PROPERTY:RTX_C_FUNCTIONS_THROW>>,/EHs,/EHsc>)
    target_compile_definitions(rtx_platform_options INTERFACE
        NOMINMAX
        NOGDI  # wingdi.h defines macros such as DeviceCapabilities and ERROR
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS  # getenv: a standard function, used on every platform
    )
endif()

# Gives an executable the UTF-8 code page on Windows, so that argv, getenv and narrow file names
# are UTF-8 as on Linux. Does nothing on other platforms.
function(rtx_use_utf8_code_page target)
    if(WIN32)
        target_sources(${target} PRIVATE "${CMAKE_SOURCE_DIR}/cmake/windows/utf8.manifest")
    endif()
endfunction()
