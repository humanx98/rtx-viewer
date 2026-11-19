# rtx_embed_text(TARGET <target> FILE <path> SYMBOL <name> [NAMESPACE <ns>])
#
# Generates a .cpp defining `extern const std::string_view <name>` (inside NAMESPACE, default
# rtx::embedded) with the content of FILE, re-generated when the file changes. The declaration
# must be written by the user (one line); no header is generated.

set(RTX_EMBED_TEXT_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/EmbedTextFile.cmake")

function(rtx_embed_text)
    cmake_parse_arguments(ARG "" "TARGET;FILE;SYMBOL;NAMESPACE" "" ${ARGN})
    if(NOT ARG_TARGET OR NOT ARG_FILE OR NOT ARG_SYMBOL)
        message(FATAL_ERROR "rtx_embed_text: TARGET, FILE and SYMBOL are required")
    endif()
    if(NOT ARG_NAMESPACE)
        set(ARG_NAMESPACE "rtx::embedded")
    endif()
    get_filename_component(_abs "${ARG_FILE}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
    set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/${ARG_TARGET}/text")
    file(MAKE_DIRECTORY "${_gen_dir}")
    set(_cpp "${_gen_dir}/${ARG_SYMBOL}.cpp")
    add_custom_command(
        OUTPUT "${_cpp}"
        COMMAND "${CMAKE_COMMAND}"
                "-DINPUT=${_abs}"
                "-DOUTPUT_CPP=${_cpp}"
                "-DSYMBOL=${ARG_SYMBOL}"
                "-DNAMESPACE=${ARG_NAMESPACE}"
                -P "${RTX_EMBED_TEXT_SCRIPT}"
        DEPENDS "${_abs}" "${RTX_EMBED_TEXT_SCRIPT}"
        COMMENT "embed text ${ARG_FILE}"
        VERBATIM
    )
    target_sources(${ARG_TARGET} PRIVATE "${_cpp}")
endfunction()
