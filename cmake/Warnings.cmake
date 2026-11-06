# Project-wide warning flags. Applied to project targets only; third_party is exempt
# (constitution, Principle I).

function(rtx_set_warnings target)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Werror
    )
endfunction()
