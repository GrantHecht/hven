################################################################################
# Run-time defaults of an HVEN_ENABLE_SANITIZERS build.
#
# The compile options (cmake/hven_compile_options.cmake) make every finding recoverable
# (-fsanitize-recover=all), so whether a program stops at one is decided at run time. The
# runtime's own default for undefined behaviour is to print the finding and go on, and the
# program then exits 0: a test would pass with the finding in its output.
#
#   hven_apply_sanitizer_defaults()
#       Gives every executable of the project cmake/sanitizers/ubsan_default_options.cpp, which
#       sets halt_on_error=1 and print_stacktrace=1. Run DEFERRED at the end of the project's top
#       directory, so it reaches every executable however its tests are registered. Does nothing
#       unless HVEN_ENABLE_SANITIZERS is on.
#
# Compiled in, not set through ctest: the ENVIRONMENT property of a test replaces the caller's
# value, and no test property reaches test discovery during the build or a program started by
# hand. The caller's UBSAN_OPTIONS is read after the compiled-in options and wins, option by
# option.
################################################################################

function(_hven_collect_executables dir out)
    set(_found "")
    get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(_t IN LISTS _targets)
        get_target_property(_type ${_t} TYPE)
        if(_type STREQUAL "EXECUTABLE")
            list(APPEND _found ${_t})
        endif()
    endforeach()
    get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(_d IN LISTS _subdirs)
        _hven_collect_executables("${_d}" _below)
        list(APPEND _found ${_below})
    endforeach()
    set(${out} "${_found}" PARENT_SCOPE)
endfunction()

function(hven_apply_sanitizer_defaults)
    if(NOT HVEN_ENABLE_SANITIZERS OR NOT SANITIZER_COMPILE_FLAGS MATCHES "-fsanitize=address")
        return()   # off, or a compiler hven_compile_options() warned about and left alone
    endif()
    # Not instrumented: the runtime calls it while it is still starting.
    add_library(hven_sanitizer_defaults OBJECT
        "${PROJECT_SOURCE_DIR}/cmake/sanitizers/ubsan_default_options.cpp")
    _hven_collect_executables("${PROJECT_SOURCE_DIR}" _executables)
    foreach(_e IN LISTS _executables)
        target_sources(${_e} PRIVATE $<TARGET_OBJECTS:hven_sanitizer_defaults>)
    endforeach()
    list(LENGTH _executables _n)
    message(STATUS "Sanitizers: undefined-behaviour findings stop the program in ${_n} executables "
        "(UBSAN_OPTIONS=halt_on_error=0 for the recoverable mode)")
endfunction()
