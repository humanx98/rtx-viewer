# Custom targets for the merge gates: `format-check` (clang-format) and `tidy` (clang-tidy).
# Both are also combined under `quality`. A missing tool fails the target with an install hint.

find_program(RTX_CLANG_FORMAT NAMES clang-format clang-format-20 clang-format-19 clang-format-18)
find_program(RTX_CLANG_TIDY NAMES clang-tidy clang-tidy-20 clang-tidy-19 clang-tidy-18)

set(RTX_FORMAT_GLOBS
    "${CMAKE_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/*.hpp"
    "${CMAKE_SOURCE_DIR}/tests/*.cpp"
    "${CMAKE_SOURCE_DIR}/tests/*.hpp"
    "${CMAKE_SOURCE_DIR}/shaders/*.glsl"
    "${CMAKE_SOURCE_DIR}/shaders/*.rgen"
    "${CMAKE_SOURCE_DIR}/shaders/*.rmiss"
    "${CMAKE_SOURCE_DIR}/shaders/*.rchit"
    "${CMAKE_SOURCE_DIR}/shaders/*.vert"
    "${CMAKE_SOURCE_DIR}/shaders/*.frag"
    "${CMAKE_SOURCE_DIR}/shaders/*.comp"
    "${CMAKE_SOURCE_DIR}/kernels/*.h"
)
file(GLOB_RECURSE RTX_FORMAT_FILES CONFIGURE_DEPENDS ${RTX_FORMAT_GLOBS})

set(RTX_TIDY_GLOBS
    "${CMAKE_SOURCE_DIR}/src/*.cpp"
)
file(GLOB_RECURSE RTX_TIDY_FILES CONFIGURE_DEPENDS ${RTX_TIDY_GLOBS})

if(RTX_CLANG_FORMAT)
    add_custom_target(format-check
        COMMAND "${RTX_CLANG_FORMAT}" --dry-run --Werror ${RTX_FORMAT_FILES}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "clang-format check"
        VERBATIM
    )
    add_custom_target(format
        COMMAND "${RTX_CLANG_FORMAT}" -i ${RTX_FORMAT_FILES}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "clang-format (in place)"
        VERBATIM
    )
else()
    add_custom_target(format-check
        COMMAND "${CMAKE_COMMAND}" -E echo
            "clang-format not found. Install it: sudo apt install clang-format"
        COMMAND "${CMAKE_COMMAND}" -E false
        COMMENT "clang-format check (tool missing)"
    )
    add_custom_target(format
        COMMAND "${CMAKE_COMMAND}" -E echo
            "clang-format not found. Install it: sudo apt install clang-format"
        COMMAND "${CMAKE_COMMAND}" -E false
    )
endif()

if(RTX_CLANG_TIDY)
    add_custom_target(tidy
        COMMAND "${RTX_CLANG_TIDY}" -p "${CMAKE_BINARY_DIR}" --quiet ${RTX_TIDY_FILES}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "clang-tidy"
        VERBATIM
    )
else()
    add_custom_target(tidy
        COMMAND "${CMAKE_COMMAND}" -E echo
            "clang-tidy not found. Install it: sudo apt install clang-tidy"
        COMMAND "${CMAKE_COMMAND}" -E false
        COMMENT "clang-tidy (tool missing)"
    )
endif()

add_custom_target(quality DEPENDS format-check tidy)
