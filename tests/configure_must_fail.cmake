# =============================================================================
# A configure of hven that must be refused.
#
# Configures SOURCE_DIR in BINARY_DIR, emptied first, with one more argument. Passes (exits 0) iff the
# configure fails AND its output, with every run of spaces and line ends read as one space (CMake wraps
# the text of an error), matches EXPECTED_REGEX.
#
# Input, all required: SOURCE_DIR, BINARY_DIR, GENERATOR, MAKE_PROGRAM, C_COMPILER, CXX_COMPILER,
# ARGUMENT, EXPECTED_REGEX.
# =============================================================================

foreach(_v IN ITEMS SOURCE_DIR BINARY_DIR GENERATOR MAKE_PROGRAM C_COMPILER CXX_COMPILER ARGUMENT
                    EXPECTED_REGEX)
    if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
        message(FATAL_ERROR "configure_must_fail.cmake: ${_v} is required")
    endif()
endforeach()

file(REMOVE_RECURSE "${BINARY_DIR}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${BINARY_DIR}" -G "${GENERATOR}"
        "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" "-DCMAKE_C_COMPILER=${C_COMPILER}"
        "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}" -DCMAKE_BUILD_TYPE=Release
        -DHVEN_BUILD_TESTS=OFF -DHVEN_BUILD_BENCH=OFF -DHVEN_BUILD_EXAMPLES=OFF "${ARGUMENT}"
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _output
    ERROR_VARIABLE _output)
string(REGEX REPLACE "[ \t\r\n]+" " " _text "${_output}")
if(_result EQUAL 0)
    message(FATAL_ERROR "the configure with ${ARGUMENT} was not refused:\n${_output}")
endif()
if(NOT _text MATCHES "${EXPECTED_REGEX}")
    message(FATAL_ERROR "the configure with ${ARGUMENT} failed without the expected text "
        "'${EXPECTED_REGEX}':\n${_output}")
endif()
