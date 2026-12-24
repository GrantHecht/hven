################################################################################
# qp/ tests: hven_qp_tests (the three QP engines' ordinary suites: walk, SSN, IPQP, the dense
# oracle, the EQP solve) and the directory's seam executable. test_ipqp_acceptance pins the A4 gate
# artifacts: the committed gate CSVs are named by absolute path (the artifact and the evaluator
# hold each other in place); the SHIPPED-defaults CSV is the placeholder's record and is never
# regenerated (CLAUDE.md section 7), the second is the same 29 cells at the measured ipqp_init_mu.
# test_route_reference is the reference-build sentinel for the route pins asserted by the walk
# tests and the seam tests (tests/support/route_reference.h); it sits in the ordinary executable
# because it needs no HVEN_TESTING build.
# Flags: the project's level, except the sources in strict_fp/ (strict floating point, below).
################################################################################

set(_hven_qp_sources)
list(APPEND _hven_qp_sources
    test_basis_factor.cpp
    test_basis_layer.cpp
    test_basis_lu_assumptions.cpp
    test_degeneracy_bands.cpp
    test_dense_oracle.cpp
    test_eqp_refine_ab.cpp
    test_eqp_solve.cpp
    test_exact_sum.cpp
    test_farkas_unbounded.cpp
    test_farkas_underflow.cpp
    test_farkas_verifier.cpp
    test_ipqp_acceptance.cpp
    test_ipqp_certification.cpp
    test_ipqp_counters.cpp
    test_ipqp_engine.cpp
    test_ipqp_kkt_layout.cpp
    test_ipqp_ladder_skip.cpp
    test_ipqp_math.cpp
    test_ipqp_mu0_rule.cpp
    test_ipqp_options.cpp
    test_ipqp_trace.cpp
    test_ipqp_warm_restart.cpp
    test_qp_boundary_refusals.cpp
    test_qp_dump.cpp
    test_qp_row_contract.cpp
    test_qp_second_order.cpp
    test_qp_second_order_limits.cpp
    test_qp_terminal_certificate.cpp
    test_qp_terminal_enforce.cpp
    test_qp_types.cpp
    test_qp_warm_start.cpp
    test_terminal_certificate_gate.cpp
    test_qp_ws_independence.cpp
    test_route_reference.cpp
    test_ssn_engine.cpp
    test_stationarity_witness.cpp
    test_walk_engine.cpp
    test_walk_engine_border.cpp
    test_walk_engine_indefinite.cpp
    test_walk_engine_tr.cpp
    test_walk_kernel_fix.cpp
    test_walk_polish_stale_face.cpp
)

# The active-set kernel is not in a build with HVEN_FP_MODE=FAST (src/CMakeLists.txt).
set(_hven_qp_kernel_seam_sources)
if(NOT HVEN_FP_MODE STREQUAL "FAST")
    list(APPEND _hven_qp_sources
        test_dual_rule.cpp
        test_exact_terminal.cpp
        test_feasibility_kernel.cpp
        test_finished_point.cpp
        test_kernel_crash.cpp
        test_kernel_expand.cpp
        test_kernel_far_sides.cpp
        test_kernel_optimality_ratio.cpp
        test_kernel_problem.cpp
        test_kernel_price_rule.cpp
        test_known_answers.cpp
        test_kernel_proofs.cpp
        test_kernel_row_sides.cpp
        test_kernel_rules_compared.cpp
        test_kernel_workspace.cpp
        test_optimality_phase.cpp
        test_quadratic_solves.cpp
        test_reduced_hessian_run.cpp
        test_reduced_space.cpp
        test_reduced_start.cpp
        test_release_ledger.cpp
        test_search_direction.cpp
    )
    set(_hven_qp_kernel_seam_sources seam/test_dual_rule_seams.cpp
        seam/test_feasibility_kernel_seams.cpp
        seam/test_factor_storage_seams.cpp
        seam/test_finished_point_seams.cpp seam/test_label_change_seams.cpp
        seam/test_label_trial_seams.cpp seam/test_optimality_phase_seams.cpp
        seam/test_reduced_hessian_run_seams.cpp seam/test_reduced_space_seams.cpp
        seam/test_release_ledger_seams.cpp)
else()
    _hven_claim_test_sources(hven_qp_tests test_dual_rule.cpp test_exact_terminal.cpp
        test_feasibility_kernel.cpp test_finished_point.cpp test_kernel_crash.cpp test_kernel_expand.cpp
        test_kernel_optimality_ratio.cpp test_kernel_problem.cpp test_kernel_price_rule.cpp
        test_kernel_far_sides.cpp test_kernel_proofs.cpp test_kernel_row_sides.cpp
        test_kernel_rules_compared.cpp
        test_kernel_workspace.cpp
        test_known_answers.cpp
        test_optimality_phase.cpp test_quadratic_solves.cpp test_reduced_hessian_run.cpp
        test_reduced_space.cpp test_reduced_start.cpp test_release_ledger.cpp
        test_search_direction.cpp
        seam/test_dual_rule_seams.cpp
        seam/test_feasibility_kernel_seams.cpp seam/test_finished_point_seams.cpp
        seam/test_factor_storage_seams.cpp
        seam/test_label_change_seams.cpp seam/test_label_trial_seams.cpp
        seam/test_optimality_phase_seams.cpp
        seam/test_reduced_hessian_run_seams.cpp seam/test_reduced_space_seams.cpp
        seam/test_release_ledger_seams.cpp)
endif()
# ... and none of its files compiles where NaN and infinity are assumed away.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT MSVC)
    add_test(NAME KernelBuildMode.RefusesFiniteMathOnly
        COMMAND ${CMAKE_CXX_COMPILER} -x c++ -ffinite-math-only -fsyntax-only
                "${HVEN_REPO_ROOT}/src/qp/kernel/build_mode.h")
    set_tests_properties(KernelBuildMode.RefusesFiniteMathOnly PROPERTIES
        PASS_REGULAR_EXPRESSION "not available in a build with HVEN_FP_MODE=FAST")
endif()

hven_add_test_executable(hven_qp_tests
    SOURCES ${_hven_qp_sources}
    INCLUDE_BENCH
    DEFINITIONS
        HVEN_QP_E2D4_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/e2-d4"
        HVEN_QP_WALK_DEGEN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/walk-degen"
        HVEN_QP_ROW_ACCURACY_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/row-accuracy"
        HVEN_QP_DEGEN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/qp-degen"
        HVEN_QP_KERNEL_FIX_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kernel-fix"
        HVEN_QPIO_PY="${CMAKE_CURRENT_SOURCE_DIR}/oracle_harness/qpio.py"
        HVEN_A4_GATE_CSV="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/a4-gate/a4-gate-shipped-defaults.csv"
        HVEN_A4_GATE_MU1E2_CSV="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/a4-gate/a4-gate-mu1e-2.csv"
        HVEN_SRC_ROOT="${HVEN_REPO_ROOT}/src")

# The strict floating-point sources of this executable, strict_fp/*.cpp (CLAUDE.md section 7):
#   - test_rank_certificate.cpp and test_descent_certificate.cpp generate their cases with
#     floating-point code (Householder, R^-1, least squares) whose results must be bit-identical in
#     every build type and on every platform (their determinism hash pins assert it);
#   - test_basis_certificate.cpp repeats a reading's written sequence of operations and compares the
#     results bit for bit;
#   - test_kernel_arithmetic.cpp and test_farkas_margin.cpp build cases at the edge of the exact
#     decisions and bounds they check;
#   - test_lusol_smoke.cpp calls the vendored sparse LU (dep/lusol-cpp) directly and is compiled
#     like the library it calls. hven links that PRIVATE, so its headers reach this executable
#     only through its own link.
target_link_libraries(hven_qp_tests PRIVATE lusol::lusol)
hven_add_strict_fp_library(hven_qp_strict_fp_tests
    LIKE hven_qp_tests
    DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/strict_fp")
target_sources(hven_qp_tests PRIVATE $<TARGET_OBJECTS:hven_qp_strict_fp_tests>)
get_target_property(_hven_qp_strict_sources hven_qp_strict_fp_tests SOURCES)
_hven_claim_test_sources(hven_qp_tests ${_hven_qp_strict_sources})

################################################################################
# QP-tier seam tests (docs/testing.md, "Seam tests"): ONE standalone executable that takes the
# library from hven_testing_library, the HVEN_TESTING build of the whole library compiled once and
# shared with the solver, ipm and sqp seam executables. Its sources are tests/qp/seam/*.cpp.
#   IPQP: the evidence-failure policy (an InertiaEvidence state other than kObserved permits a step
#     only at a conservative rho floor and downgrades the certificate) and the two terminal inertia
#     states the certification read can report (PERTURBED, UNREADABLE) are unreachable from any
#     legal subproblem on this backend. The hook is one function in src/qp/ipqp/ipqp_engine.cpp
#     (no session file, nothing MPL-derived, no deviation). The kUnavailable case is an Accelerate
#     path and stays UNOBSERVED until real Mac hardware runs it (CLAUDE.md section 6).
#   WALK: which BRANCH a minor took, which constraint, which SIDE, by which drop ROUTE, and what the
#     working SET was live inside one iteration and leave no trace outside it. The hooks are in
#     src/qp/walk/walk_engine.cpp (Apache-2.0, this repository's; no notices/ entry).
#   SSN: the dense solve gates under a wounded factor (DenseSolveFaultInjector).
# The D4QP dump fixtures (qp/support/qp_dump.h) are read in place, absolute so ctest's working
# directory is irrelevant.
################################################################################

# Its own executable, because the test replaces the global operator new.
hven_add_isolated_test_executable(hven_qp_alloc_tests
    SOURCES test_strict_fp_allocation.cpp)

hven_add_seam_executable(hven_qp_seam_tests
    WHOLE_LIBRARY
    SOURCES
        seam/test_basis_factor_seams.cpp
        seam/test_basis_layer_seams.cpp
        seam/test_dense_solve_wound_seams.cpp
        ${_hven_qp_kernel_seam_sources}
        seam/test_ipqp_seams.cpp
        seam/test_qp_anti_cycling_arm.cpp
        seam/test_qp_ascent_footprint.cpp
        seam/test_qp_ascent_guard.cpp
        seam/test_qp_border_certificate.cpp
        seam/test_qp_certificate_sign.cpp
        seam/test_qp_convex_certificate.cpp
        seam/test_qp_cycle_proof.cpp
        seam/test_qp_degeneracy_arm.cpp
        seam/test_qp_dense_arm.cpp
        seam/test_qp_dump_seams.cpp
        seam/test_qp_flat_face_saddle.cpp
        seam/test_qp_implied_blocker.cpp
        seam/test_qp_issue18_accuracy_stop.cpp
        seam/test_qp_latch_reason.cpp
        seam/test_qp_platform_retake.cpp
        seam/test_qp_rank_repair.cpp
        seam/test_qp_retained_analyses.cpp
        seam/test_qp_row_accuracy.cpp
        seam/test_qp_refused_exchange.cpp
        seam/test_qp_release_readmission.cpp
        seam/test_qp_saddle_exit.cpp
        seam/test_qp_saddle_shift.cpp
        seam/test_qp_second_order_seams.cpp
        seam/test_qp_stagnation_stop.cpp
        seam/test_qp_standstill_retreat.cpp
        seam/test_qp_unrun_dependency_test.cpp
        seam/test_qp_walk_degen.cpp
        seam/test_qp_walk_seam.cpp
        seam/test_qp_witness_seams.cpp
        seam/test_qp_zero_motion_cap.cpp
    DEFINITIONS
        HVEN_QP_E2D4_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/e2-d4"
        HVEN_QP_WALK_DEGEN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/walk-degen"
        HVEN_QP_ROW_ACCURACY_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/row-accuracy"
        HVEN_QP_DEGEN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/qp-degen")

################################################################################
# L4 replay tool (stationarity-witness reading round, design v3 delta section 7): a TEST-ONLY
# plain executable (no gtest, no ctest registration, not linked into hven::hven) that loads
# QPCSDUMP files and prints the library's reading per dump for tests/qp/witness_replay/
# compare_l4.py to set against the offline reference. Its source is outside the globbed
# tests/qp/*.cpp set on purpose (it is a tool, not a test). Run by hand, serialized on a quiet
# machine.
################################################################################

add_executable(hven_witness_replay witness_replay/witness_replay.cpp)
target_link_libraries(hven_witness_replay PRIVATE hven::hven)
target_compile_options(hven_witness_replay PRIVATE ${COMPILE_FLAGS})
target_include_directories(hven_witness_replay PRIVATE ${HVEN_TESTS_INCLUDE_ROOT})
set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_witness_replay)

################################################################################
# QP oracle harness (tests/qp/oracle_harness/README.md): a TEST-ONLY plain executable, like
# hven_witness_replay above (no gtest, no ctest registration), that replays one D4QP dump under
# named arms and writes each arm's exported point for the harness's Python judge. Run by hand
# serialized on a quiet machine through the harness scripts.
################################################################################

add_executable(hven_qp_oracle_replay oracle_harness/qp_oracle_replay.cpp)
target_link_libraries(hven_qp_oracle_replay PRIVATE hven::hven)
target_compile_options(hven_qp_oracle_replay PRIVATE ${COMPILE_FLAGS})
target_include_directories(hven_qp_oracle_replay PRIVATE ${HVEN_TESTS_INCLUDE_ROOT})
if(NOT HVEN_FP_MODE STREQUAL "FAST")
    target_compile_definitions(hven_qp_oracle_replay PRIVATE HVEN_QPH_KERNEL=1)
endif()
set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_qp_oracle_replay)

# The harness's per-minor companion (qp_trace_replay.cpp): the same replay, one arm, built against
# the HVEN_TESTING library so the walk's read-only trace seam (walk_trace.h) is live. A diagnostic
# tool: no gtest, no ctest registration. Run by hand, serialized on a quiet machine.
_hven_testing_library()
add_executable(hven_qp_trace_replay $<TARGET_OBJECTS:hven_testing_library>
    $<TARGET_OBJECTS:hven_strict_fp_testing>
    oracle_harness/qp_trace_replay.cpp)
target_compile_definitions(hven_qp_trace_replay PRIVATE
    $<TARGET_PROPERTY:hven,COMPILE_DEFINITIONS> HVEN_TESTING=1)
target_include_directories(hven_qp_trace_replay PRIVATE
    $<TARGET_PROPERTY:hven,INCLUDE_DIRECTORIES> ${HVEN_TESTS_INCLUDE_ROOT})
target_link_libraries(hven_qp_trace_replay PRIVATE
    Eigen3::Eigen fmt::fmt-header-only lusol::lusol Threads::Threads ${LINK_LIBS})
if(APPLE)
    target_link_libraries(hven_qp_trace_replay PRIVATE AccelerateSparse::AccelerateSparse)
endif()
target_compile_options(hven_qp_trace_replay PRIVATE ${COMPILE_FLAGS})

################################################################################
# QP kernel dump (kernel_dump/kernel_dump.cpp): a TEST-ONLY plain executable, like
# hven_witness_replay above (no gtest, no ctest registration). It writes everything the active-set
# kernel returns for 12000 random problems, so that the results of two builds can be compared byte
# for byte. A build with HVEN_FP_MODE=FAST does not contain the kernel.
################################################################################

if(NOT HVEN_FP_MODE STREQUAL "FAST")
    add_executable(hven_qp_kernel_dump kernel_dump/kernel_dump.cpp)
    target_link_libraries(hven_qp_kernel_dump PRIVATE hven::hven)
    target_compile_options(hven_qp_kernel_dump PRIVATE ${COMPILE_FLAGS})
    target_include_directories(hven_qp_kernel_dump PRIVATE ${HVEN_TESTS_INCLUDE_ROOT})
    set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_qp_kernel_dump)
endif()

################################################################################
# QP kernel sets (kernel_sets/kernel_sets.cpp): a TEST-ONLY plain executable like the one above. It
# solves problems with a known answer (support/known_answers.h) and judges every end. The problems
# and the judgement have a test in hven_qp_tests, test_known_answers.cpp.
################################################################################

if(NOT HVEN_FP_MODE STREQUAL "FAST")
    add_executable(hven_qp_kernel_sets kernel_sets/kernel_sets.cpp)
    target_link_libraries(hven_qp_kernel_sets PRIVATE hven::hven)
    target_compile_options(hven_qp_kernel_sets PRIVATE ${COMPILE_FLAGS})
    target_include_directories(hven_qp_kernel_sets PRIVATE ${HVEN_TESTS_INCLUDE_ROOT})
    set_property(GLOBAL APPEND PROPERTY HVEN_ORDINARY_TEST_TARGETS hven_qp_kernel_sets)
endif()

################################################################################
# The Python dump reader's self-test (tests/qp/oracle_harness/qpio_selftest.py): qpio.py's grammar
# by version, the twin of QpDump.* (test_qp_dump.cpp). Run isolated (`-I`) wherever a Python 3
# interpreter is found; the grammar needs neither numpy nor scipy. The third argument is the
# build's route verdict (tests/CMakeLists.txt's dispatch probe, the same decision that sets
# HVEN_TEST_ROUTE_REFERENCE): the writer round trip's two replay PROCESSES are compared line for
# line on the reference build only; off it, status exactly and the rest reported
# (docs/testing.md "The reference build").
################################################################################

if(_hven_reference_dispatch)
    set(_hven_qpio_route reference)
else()
    set(_hven_qpio_route off-reference)
endif()
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME QpDump.PythonReader
        COMMAND Python3::Interpreter -I
            "${CMAKE_CURRENT_SOURCE_DIR}/oracle_harness/qpio_selftest.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/fixtures" $<TARGET_FILE:hven_qp_oracle_replay>
            ${_hven_qpio_route})
    # The checks of the replay's kernel arms (oracle_harness/kernel_judge.py) on answers made by hand.
    add_test(NAME QpOracleHarness.KernelJudge
        COMMAND Python3::Interpreter -I
            "${CMAKE_CURRENT_SOURCE_DIR}/oracle_harness/kernel_judge_selftest.py")
    # No script of oracle_harness/ takes a problem reserved for final evaluation (reserved_names.py).
    add_test(NAME QpOracleHarness.ReservedNames
        COMMAND Python3::Interpreter -I
            "${CMAKE_CURRENT_SOURCE_DIR}/oracle_harness/reserved_names_selftest.py")
else()
    message(STATUS "hven tests: no Python 3 interpreter; QpDump.PythonReader, "
                   "QpOracleHarness.KernelJudge and QpOracleHarness.ReservedNames are not registered")
endif()
