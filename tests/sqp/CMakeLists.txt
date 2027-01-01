################################################################################
# sqp/ tests: hven_sqp_tests: the SQP engine's own contract (the QP dispatch, the lift oracle, the
# continuation, the predictor, the quasi-Newton models, the HS battery) and the directory's seam
# executable.
# Flags: the project's level.
################################################################################

set(_hven_sqp_sources)
list(APPEND _hven_sqp_sources
    test_active_set_kernel_driver.cpp
    test_activity_telemetry.cpp
    test_all_rows_approach.cpp
    test_assembly_eval_seam.cpp
    test_backend_analysis_tally.cpp
    test_sqp_bound_complementarity.cpp
    test_caller_step_limit_and_qp_dump.cpp
    test_column_scaling.cpp
    test_continuation.cpp
    test_curvature_excess.cpp
    test_derived_subproblem_screen.cpp
    test_disproved_entry.cpp
    test_elastic_multiplier_stop.cpp
    test_elastic_rung_vehicle.cpp
    test_elastic_usable_step.cpp
    test_elastic_witness_start.cpp
    test_end_check.cpp
    test_equality_basis_driver.cpp
    test_equality_basis_unit.cpp
    test_first_violation_limit.cpp
    test_funnel.cpp
    test_hs_battery.cpp
    test_hs_sweeps.cpp
    test_initial_multiplier_estimate.cpp
    test_ipqp_dispatch.cpp
    test_infeasibility_flag.cpp
    test_inner_boundary.cpp
    test_iteration_telemetry.cpp
    test_kernel_left_end.cpp
    test_kernel_radius.cpp
    test_lbfgs_damped.cpp
    test_linearized_infeasibility.cpp
    test_nlp_kkt_check.cpp
    test_predictor.cpp
    test_problem_scaling.cpp
    test_qn_models.cpp
    test_qp_cap_levers.cpp
    test_qp_lift_oracle.cpp
    test_qp_mode_sites.cpp
    test_qp_inexact_acceptance.cpp
    test_qp_row_limit.cpp
    test_qp_row_limit_solves.cpp
    test_terminal_certificate_counter_fold.cpp
    test_cycle_proof_counter_fold.cpp
    test_restoration_arc.cpp
    test_relative_end_test.cpp
    test_relative_optimality.cpp
    test_restoration_second_order.cpp
    test_restoration_speed.cpp
    test_resume_nonfinite_hessian.cpp
    test_scale_smoke.cpp
    test_sqp_asked_subproblems.cpp
    test_sqp_box_trials.cpp
    test_sqp_complementarity_measure.cpp
    test_sqp_evaluation_errors.cpp
    test_sqp_scaled_verdicts.cpp
    test_sqp_sign_sweep_label.cpp
    test_sqp_qn_mode.cpp
    test_sqp_radius_rules.cpp
    test_sqp_restoration.cpp
    test_sqp_solver.cpp
    test_start_point_projection.cpp
    test_tiny_jacobian_rows.cpp
    test_trace_messages_sqp.cpp
    test_tu0_levers.cpp
    test_warm_ingest_complementarity.cpp
)

# The active-set QP kernel.
list(APPEND _hven_sqp_sources test_kernel_qp_adapter.cpp test_kernel_low_rank.cpp)
set(_hven_sqp_kernel_seam_sources seam/test_active_set_kernel_driver_seams.cpp
    seam/test_kernel_corrections_seams.cpp seam/test_kernel_elastic_rungs_seams.cpp
    seam/test_kernel_last_point_seams.cpp seam/test_kernel_low_rank_seams.cpp
    seam/test_kernel_qp_adapter_seams.cpp seam/test_kernel_restoration_seams.cpp)

hven_add_test_executable(hven_sqp_tests
    SOURCES ${_hven_sqp_sources}
    DEFINITIONS
        HVEN_QP_E2D4_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../qp/fixtures/e2-d4"
        HVEN_SQP_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
        HVEN_SRC_ROOT="${HVEN_REPO_ROOT}/src"
        HVEN_HAS_QP_KERNEL=1
    TEST_FILTER "-ScaleF7Slow.*")

# test_qp_mode_sites SCANS the SQP driver's files under src/sqp (HVEN_SRC_ROOT, absolute so the
# test does not depend on ctest's working directory). It reads source text, does not parse C++, and
# requires every kernel invocation in them to be covered by a nearby `qp.mode` emit or to carry an
# explicit `// trace:` marker; the test asserts the files exist and hold the invocations it
# expects, so a wrong path fails loudly rather than scanning nothing. test_elastic_witness_start
# reads the E2-D4 dump fixtures in place, absolute as for the QP seam executable.

# TEST_FILTER excludes the ScaleF7Slow suite from ctest REGISTRATION, so the per-commit `ctest` run
# never executes it. The tests are built and ordinary gtests; run them directly with
#     ./tests/sqp/hven_sqp_tests --gtest_filter='ScaleF7Slow.*'
# They must run in the phase-gate Debug sweep and in Release CI gate runs; see the
# banners in test_scale_smoke.cpp and test_hs_sweeps.cpp for each member's measured cost.

# Continuation.ProbeBudgetBoundsAFailingProposal takes ~780 s in Debug, above the default ctest
# timeout, and 960 to 1300 s in Debug with the address and undefined-behaviour sanitizers.
# gtest_discover_tests() tests do not exist at configure time (a generated script
# defines them at ctest time), so set_tests_properties() here would fail to find the test: append a
# second include file, after gtest_discover_tests()'s own, that raises that one test's TIMEOUT once
# it is defined. ctest does not know the build's options when it reads that file, so the limit is
# chosen here.
if(HVEN_ENABLE_SANITIZERS OR HVEN_ENABLE_MSAN OR CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(HVEN_PROBE_BUDGET_TEST_TIMEOUT 3600)
else()
    set(HVEN_PROBE_BUDGET_TEST_TIMEOUT 1200)
endif()
configure_file(cmake/continuation_probe_budget_timeout.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/continuation_probe_budget_timeout.cmake" @ONLY)
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
    "${CMAKE_CURRENT_BINARY_DIR}/continuation_probe_budget_timeout.cmake")

################################################################################
# SQP seam tests (docs/testing.md, "Seam tests"): the equality-basis seam and the ladder seam
# (hven/detail/sqp/equality_basis_testing.h, ladder_testing.h), both in sqp_solver.cpp, whose
# transitive closure is the whole library, so the executable takes the library from
# hven_testing_library and does not link hven::hven.
################################################################################

hven_add_seam_executable(hven_sqp_seam_tests
    WHOLE_LIBRARY
    SOURCES
        ${_hven_sqp_kernel_seam_sources}
        seam/test_sqp_equality_basis_seams.cpp
        seam/test_sqp_inner_boundary_seams.cpp
        seam/test_sqp_ladder_seams.cpp
        seam/test_sqp_optimal_answer_seams.cpp
        seam/test_sqp_polish_solve_seams.cpp
        seam/test_sqp_second_order_seams.cpp
        seam/test_sqp_witness_fold_seams.cpp)

# hven_s0_ab_dump: the second-order report's A/B regression dump (tools/s0_ab_dump.cpp's
# banner). Test-only, never registered with ctest: it writes every pre-existing result field of
# its cells so a BASE build and a build with the report can be compared field by field.
add_executable(hven_s0_ab_dump tools/s0_ab_dump.cpp)
target_link_libraries(hven_s0_ab_dump PRIVATE hven::hven)
target_compile_options(hven_s0_ab_dump PRIVATE ${COMPILE_FLAGS})
target_include_directories(hven_s0_ab_dump PRIVATE ${HVEN_TESTS_INCLUDE_ROOT})
set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_s0_ab_dump)
