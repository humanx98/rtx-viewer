# Project-wide warning flags. Applied to project targets only; third_party is exempt
# (constitution, Principle I).

function(rtx_set_warnings target)
    if(MSVC)
        # /W4 covers -Wall -Wextra -Wshadow; the numbered warnings are off by default and match
        # the remaining GCC flags (feature 006, research R2). C4365 (-Wsign-conversion) is left
        # out: MSVC reports it inside standard library templates in spite of /external:W0.
        target_compile_options(${target} PRIVATE
            /W4
            /WX
            /w14242  # conversion, possible loss of data
            /w14254  # conversion between bit fields, possible loss of data
            /w14263  # member function does not override a virtual one
            /w14265  # virtual functions but no virtual destructor
            /w14287  # unsigned / negative constant mismatch
            /w14296  # expression is always true or false
            /external:anglebrackets
            /external:W0
        )
    else()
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
    endif()
endfunction()
