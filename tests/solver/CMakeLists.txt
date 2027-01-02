################################################################################
# solver/ tests: hven_solver_tests: the types in include/hven/solver/ that belong to neither engine
# (the status vocabulary, the result core, the shared diagnostics) and the behaviours both engines
# share (stop token, limits, evaluation failure, threads, dense policy). Links hven::hven and
# nothing engine-specific. HVEN_SRC_ROOT is absolute (see tests/CMakeLists.txt's HVEN_SRC_DIR
# note); test_message_sites scans ipm_solver.cpp and the SQP driver's files under it.
# Flags: RELEASE_O1 (the directory rule in tests/CMakeLists.txt).
################################################################################

set(_hven_solver_sources
    test_best_iterate.cpp
    test_callback.cpp
    test_caller_unit_diagnostics.cpp
    test_concurrency.cpp
    test_counters_dump.cpp
    test_dense_arm_engines.cpp
    test_dense_auto.cpp
    test_evaluation_failure.cpp
    test_exit_door_walk.cpp
    test_experimental_counters.cpp
    test_experimental_options.cpp
    test_funnel_constants.cpp
    test_infinite_bound.cpp
    test_iteration_history.cpp
    test_limits.cpp
    test_message_sites.cpp
    test_nonfinite_positions.cpp
    test_options.cpp
    test_options_dump.cpp
    test_options_reference.cpp
    test_solve_after_throw.cpp
    test_solve_overloads.cpp
    test_solve_result.cpp
    test_status_mapping.cpp
    test_validate_refusals.cpp
    test_solver_move.cpp
    test_solver_reentry.cpp
    test_stop_token.cpp
    test_qp_subproblems_doc.cpp
    test_result_row_values.cpp
    test_threads.cpp
)

hven_add_test_executable(hven_solver_tests
    SOURCES ${_hven_solver_sources}
    RELEASE_O1
    DEFINITIONS
        HVEN_SRC_ROOT="${HVEN_REPO_ROOT}/src"
        HVEN_OPTIONS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/options_dump"
        HVEN_EXPERIMENTAL_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/experimental_dump"
        HVEN_SOURCE_DIR="${HVEN_REPO_ROOT}")

################################################################################
# The generated options reference (docs/options-reference.md). `hven_options_reference` writes
# write_options_reference()'s output to the path it is given (stdout without one); it is a
# test-side tool, never installed. `cmake --build <dir> --target options-reference` regenerates the
# checked-in file; OptionsReference.CheckedInFileIsCurrent (test_options_reference.cpp) fails when
# the file and the generator disagree and prints this command.
################################################################################

add_executable(hven_options_reference tools/options_reference_main.cpp)
target_link_libraries(hven_options_reference PRIVATE hven::hven)
target_compile_options(hven_options_reference PRIVATE ${COMPILE_FLAGS})
add_custom_target(options-reference
    COMMAND hven_options_reference "${HVEN_REPO_ROOT}/docs/options-reference.md"
    DEPENDS hven_options_reference
    COMMENT "Regenerating docs/options-reference.md"
    VERBATIM)

# The generated counters reference (docs/counters-reference.md), from the counter tables' rows
# (include/hven/core/solver_counters.h) the same way. A test-side tool, never installed.
add_executable(hven_counters_reference tools/counters_reference_main.cpp)
target_link_libraries(hven_counters_reference PRIVATE hven::hven)
target_compile_options(hven_counters_reference PRIVATE ${COMPILE_FLAGS})
add_custom_target(counters-reference
    COMMAND hven_counters_reference "${HVEN_REPO_ROOT}/docs/counters-reference.md"
    DEPENDS hven_counters_reference
    COMMENT "Regenerating docs/counters-reference.md"
    VERBATIM)
add_test(NAME CountersReference.CheckedInFileIsCurrent
    COMMAND hven_counters_reference --check "${HVEN_REPO_ROOT}/docs/counters-reference.md")

################################################################################
# The option and counter structs' member comments are generated from the same tables:
# `hven_options_reference --header-docs <file>` and `hven_counters_reference --header-docs <file>`
# write every row's doc as JSON, and scripts/sync_header_docs.py writes it as the `///` block above
# each member (`--write`) or fails on any difference (`--check`). `cmake --build <dir> --target
# header-docs` regenerates the headers; HeaderDocs.InSync fails when a header comment and its table
# row disagree (a hand edit of a generated comment included). HeaderDocs.Generate and
# HeaderDocs.GenerateCounters are its fixture setup, so `ctest -R HeaderDocs.InSync` runs all three.
################################################################################

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    set(HVEN_HEADER_DOCS_JSON "${CMAKE_CURRENT_BINARY_DIR}/header_docs.json")
    set(HVEN_COUNTER_DOCS_JSON "${CMAKE_CURRENT_BINARY_DIR}/counter_header_docs.json")
    add_custom_target(header-docs
        COMMAND hven_options_reference --header-docs "${HVEN_HEADER_DOCS_JSON}"
        COMMAND hven_counters_reference --header-docs "${HVEN_COUNTER_DOCS_JSON}"
        COMMAND Python3::Interpreter -I "${HVEN_REPO_ROOT}/scripts/sync_header_docs.py" --write
                "${HVEN_HEADER_DOCS_JSON}" "${HVEN_COUNTER_DOCS_JSON}" --repo "${HVEN_REPO_ROOT}"
        DEPENDS hven_options_reference hven_counters_reference
        COMMENT "Regenerating the option and counter structs' member comments from their tables"
        VERBATIM)
    add_test(NAME HeaderDocs.Generate
        COMMAND hven_options_reference --header-docs "${HVEN_HEADER_DOCS_JSON}")
    set_tests_properties(HeaderDocs.Generate PROPERTIES FIXTURES_SETUP hven_header_docs)
    add_test(NAME HeaderDocs.GenerateCounters
        COMMAND hven_counters_reference --header-docs "${HVEN_COUNTER_DOCS_JSON}")
    set_tests_properties(HeaderDocs.GenerateCounters PROPERTIES FIXTURES_SETUP hven_header_docs)
    add_test(NAME HeaderDocs.InSync
        COMMAND Python3::Interpreter -I "${HVEN_REPO_ROOT}/scripts/sync_header_docs.py" --check
                "${HVEN_HEADER_DOCS_JSON}" "${HVEN_COUNTER_DOCS_JSON}" --repo "${HVEN_REPO_ROOT}")
    set_tests_properties(HeaderDocs.InSync PROPERTIES FIXTURES_REQUIRED hven_header_docs)
else()
    message(STATUS "hven tests: HeaderDocs.* need python3; not registered")
endif()

################################################################################
# Shared-engine seam tests (docs/testing.md, "Seam tests"). The sources drive BOTH engines through
# the public handles, so the executable takes the whole library from hven_testing_library and does
# not link hven::hven. test_backend_error_seams: the backend-failure half of the exception
# contract, on the linear layer's analyze/factorize injectors. test_stop_poll_seams: the
# intra-iteration stop polls (StopPollSeam, detail/core/stop_poll.h). test_thread_limit_seams: a
# count above the limit of MKL's sparse factorization.
################################################################################

hven_add_seam_executable(hven_solver_seam_tests
    WHOLE_LIBRARY
    SOURCES
        seam/test_backend_error_seams.cpp
        seam/test_experimental_registry_seams.cpp
        seam/test_stop_poll_seams.cpp
        seam/test_thread_limit_seams.cpp
    DEFINITIONS
        HVEN_OPTIONS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/options_dump")

# The thread limit's tests once more where OpenMP allows a process fewer threads than that limit:
# the runtime reads the variable at its start, so it takes a process of its own.
add_test(NAME ThreadLimitSeam.UnderAnOpenMpThreadLimit
         COMMAND hven_solver_seam_tests --gtest_filter=ThreadLimitSeam.*)
set_tests_properties(ThreadLimitSeam.UnderAnOpenMpThreadLimit PROPERTIES ENVIRONMENT
    OMP_THREAD_LIMIT=2)

# Under ctest --parallel: this test's time-limit exit uses a 50 ms limit and a callback that sleeps
# past it from the second event on. On a loaded machine the first iteration alone can outlast the
# limit, before any iterate is tracked. It runs alone.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/run_serial.cmake"
    "set_tests_properties(\n"
    "    ReturnBestForcedExits.TheLimitExitsSubstituteUnderOnLimitAndOnAnyNonOptimalOnly\n"
    "    PROPERTIES RUN_SERIAL TRUE)\n")
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
    "${CMAKE_CURRENT_BINARY_DIR}/run_serial.cmake")
