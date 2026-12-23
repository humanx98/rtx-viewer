# Detects the HIP runtime (ROCm on Linux, a HIP SDK on Windows) for the HIPRT backend (constitution, Principle VII; feature 004,
# research R4). Never fails configuration: without HIP the backend is simply not built.
#
# Inputs:  RTX_ENABLE_HIPRT (option), HIP_PATH (cache variable or environment), ROCM_PATH (env)
# Outputs: RTX_HAVE_HIPRT (ON/OFF), RTX_HIP_ROOT, RTX_HIP_LIB_DIR, RTX_HIP_LIBRARY and
#          RTX_HIPRTC_LIBRARY (full paths), RTX_HIP_VERSION_STR

option(RTX_ENABLE_HIPRT "Build the HIPRT backend (needs HIP: ROCm or the HIP SDK)" ON)

set(RTX_HAVE_HIPRT OFF)
set(RTX_HIP_ROOT "")
set(RTX_HIP_LIB_DIR "")
set(RTX_HIP_LIBRARY "")
set(RTX_HIPRTC_LIBRARY "")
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
if(WIN32)
    # The variables hold native paths; the library names carry versions, e.g. amdhip64_7.dll and
    # hiprtc0715.dll.
    list(TRANSFORM _rtx_hip_candidates REPLACE "\\\\" "/")
    set(_rtx_hip_lib_subdir "bin")
    set(_rtx_hip_pattern "amdhip64_*.dll")
    set(_rtx_hiprtc_pattern "hiprtc[0-9]*.dll")
else()
    list(APPEND _rtx_hip_candidates "/opt/rocm")
    set(_rtx_hip_lib_subdir "lib")
    set(_rtx_hip_pattern "libamdhip64.so")
    set(_rtx_hiprtc_pattern "libhiprtc.so")
endif()

# The newest library in `dir` that matches `pattern`, or an empty string.
function(_rtx_newest_library dir pattern out_var)
    file(GLOB _found "${dir}/${pattern}")
    list(SORT _found COMPARE NATURAL ORDER DESCENDING)
    set(_first "")
    if(_found)
        list(GET _found 0 _first)
    endif()
    set(${out_var} "${_first}" PARENT_SCOPE)
endfunction()

if(RTX_ENABLE_HIPRT)
    foreach(_root IN LISTS _rtx_hip_candidates)
        get_filename_component(_root_abs "${_root}" ABSOLUTE)
        _rtx_newest_library("${_root_abs}/${_rtx_hip_lib_subdir}" "${_rtx_hip_pattern}" _hip)
        _rtx_newest_library("${_root_abs}/${_rtx_hip_lib_subdir}" "${_rtx_hiprtc_pattern}" _hiprtc)
        if(_hip AND _hiprtc)
            set(RTX_HIP_ROOT "${_root_abs}")
            set(RTX_HIP_LIB_DIR "${RTX_HIP_ROOT}/${_rtx_hip_lib_subdir}")
            set(RTX_HIP_LIBRARY "${_hip}")
            set(RTX_HIPRTC_LIBRARY "${_hiprtc}")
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
        "HIPRT backend: disabled (HIP runtime not found: looked for "
        "${_rtx_hip_lib_subdir}/${_rtx_hip_pattern} and "
        "${_rtx_hip_lib_subdir}/${_rtx_hiprtc_pattern} in ${_looked}; "
        "pass -DHIP_PATH=<HIP root> to enable)")
endif()

unset(_rtx_hip_candidates)
