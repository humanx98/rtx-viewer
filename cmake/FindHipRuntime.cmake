# Detects the ROCm/HIP runtime for the HIPRT backend (constitution, Principle VII; feature 004,
# research R4). Never fails configuration: without HIP the backend is simply not built.
#
# Inputs:  RTX_ENABLE_HIPRT (option), HIP_PATH (cache variable or environment), ROCM_PATH (env)
# Outputs: RTX_HAVE_HIPRT (ON/OFF), RTX_HIP_ROOT, RTX_HIP_LIB_DIR, RTX_HIP_VERSION_STR

option(RTX_ENABLE_HIPRT "Build the HIPRT backend (needs ROCm/HIP)" ON)

set(RTX_HAVE_HIPRT OFF)
set(RTX_HIP_ROOT "")
set(RTX_HIP_LIB_DIR "")
set(RTX_HIP_VERSION_STR "0.0")

set(_rtx_hip_candidates "")
if(HIP_PATH)
    list(APPEND _rtx_hip_candidates "${HIP_PATH}")
endif()
if(DEFINED ENV{HIP_PATH} AND NOT "$ENV{HIP_PATH}" STREQUAL "")
    list(APPEND _rtx_hip_candidates "$ENV{HIP_PATH}")
endif()
if(DEFINED ENV{ROCM_PATH} AND NOT "$ENV{ROCM_PATH}" STREQUAL "")
    list(APPEND _rtx_hip_candidates "$ENV{ROCM_PATH}")
endif()
list(APPEND _rtx_hip_candidates "/opt/rocm")

if(RTX_ENABLE_HIPRT)
    foreach(_root IN LISTS _rtx_hip_candidates)
        if(EXISTS "${_root}/lib/libamdhip64.so" AND EXISTS "${_root}/lib/libhiprtc.so")
            get_filename_component(RTX_HIP_ROOT "${_root}" ABSOLUTE)
            set(RTX_HIP_LIB_DIR "${RTX_HIP_ROOT}/lib")
            set(RTX_HAVE_HIPRT ON)
            break()
        endif()
    endforeach()
endif()

if(RTX_HAVE_HIPRT)
    # Informational only (HIPRT records it in its headers).
    set(_hip_version_header "${RTX_HIP_ROOT}/include/hip/hip_version.h")
    if(EXISTS "${_hip_version_header}")
        file(STRINGS "${_hip_version_header}" _major REGEX "#define HIP_VERSION_MAJOR +[0-9]+")
        file(STRINGS "${_hip_version_header}" _minor REGEX "#define HIP_VERSION_MINOR +[0-9]+")
        string(REGEX REPLACE ".*HIP_VERSION_MAJOR +([0-9]+).*" "\\1" _major "${_major}")
        string(REGEX REPLACE ".*HIP_VERSION_MINOR +([0-9]+).*" "\\1" _minor "${_minor}")
        set(RTX_HIP_VERSION_STR "${_major}.${_minor}")
    endif()
    message(STATUS "HIPRT backend: enabled (HIP runtime ${RTX_HIP_VERSION_STR} at ${RTX_HIP_ROOT})")
elseif(NOT RTX_ENABLE_HIPRT)
    message(STATUS "HIPRT backend: disabled (option RTX_ENABLE_HIPRT is OFF)")
else()
    list(JOIN _rtx_hip_candidates ", " _looked)
    message(STATUS
        "HIPRT backend: disabled (HIP runtime not found: looked for lib/libamdhip64.so and "
        "lib/libhiprtc.so in ${_looked}; pass -DHIP_PATH=<rocm root> to enable)")
endif()

unset(_rtx_hip_candidates)
