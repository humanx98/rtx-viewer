# rtx_embed_shaders(TARGET <target> SHADERS <glsl files...>)
#
# For every shader: compile GLSL -> SPIR-V with glslc at build time (with a depfile so that
# #include'd files trigger rebuilds), then generate a .cpp that embeds the SPIR-V words and a
# header that declares it:
#
#     namespace rtx::shaders { extern const std::span<const std::uint32_t> <name>_spv; }
#
# where <name> is the shader file name with every non-alphanumeric character replaced by '_'
# (raygen.rgen -> raygen_rgen_spv). The header is "shaders/<name>_spv.hpp".

set(RTX_EMBED_SPIRV_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/EmbedSpirvFile.cmake")

function(rtx_embed_shaders)
    cmake_parse_arguments(ARG "" "TARGET" "SHADERS;INCLUDE_DIRS" ${ARGN})
    if(NOT ARG_TARGET)
        message(FATAL_ERROR "rtx_embed_shaders: TARGET is required")
    endif()

    # Extra -I directories (shared GLSL includes), in addition to each shader's own directory.
    set(_include_flags "")
    foreach(_dir IN LISTS ARG_INCLUDE_DIRS)
        list(APPEND _include_flags -I "${_dir}")
    endforeach()

    set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/${ARG_TARGET}")
    set(_spv_dir "${CMAKE_CURRENT_BINARY_DIR}/spirv/${ARG_TARGET}")
    file(MAKE_DIRECTORY "${_gen_dir}/shaders" "${_spv_dir}")

    foreach(_shader IN LISTS ARG_SHADERS)
        get_filename_component(_abs "${_shader}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
        get_filename_component(_file "${_abs}" NAME)
        get_filename_component(_dir "${_abs}" DIRECTORY)
        string(MAKE_C_IDENTIFIER "${_file}" _ident)
        set(_spv "${_spv_dir}/${_file}.spv")
        set(_dep "${_spv_dir}/${_file}.d")
        set(_cpp "${_gen_dir}/shaders/${_ident}_spv.cpp")
        set(_hpp "${_gen_dir}/shaders/${_ident}_spv.hpp")

        add_custom_command(
            OUTPUT "${_spv}"
            COMMAND "${Vulkan_GLSLC_EXECUTABLE}"
                    --target-env=vulkan1.3 -O
                    -I "${_dir}" ${_include_flags}
                    -MD -MF "${_dep}"
                    "${_abs}" -o "${_spv}"
            DEPFILE "${_dep}"
            MAIN_DEPENDENCY "${_abs}"
            COMMENT "glslc ${_file}"
            VERBATIM
        )

        add_custom_command(
            OUTPUT "${_cpp}" "${_hpp}"
            COMMAND "${CMAKE_COMMAND}"
                    "-DINPUT=${_spv}"
                    "-DOUTPUT_CPP=${_cpp}"
                    "-DOUTPUT_HPP=${_hpp}"
                    "-DSYMBOL=${_ident}_spv"
                    -P "${RTX_EMBED_SPIRV_SCRIPT}"
            DEPENDS "${_spv}" "${RTX_EMBED_SPIRV_SCRIPT}"
            COMMENT "embed ${_file}.spv"
            VERBATIM
        )

        target_sources(${ARG_TARGET} PRIVATE "${_cpp}" "${_hpp}")
    endforeach()

    target_include_directories(${ARG_TARGET} PRIVATE "${_gen_dir}")
endfunction()
