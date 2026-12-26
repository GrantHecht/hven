// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental counters' identities: one X-macro row per live counter.
///
/// EXPERIMENTAL SURFACE: every counter listed here may change or be removed in any release, a
/// patch included (docs/stability.md). This header defines nothing but the macro, so library code
/// can expand it without defining a tag type; callers name counters through
/// <hven/experimental/counters.h>. Each counter's contract is in docs/counters-reference.md.
///
/// `X(Tag, id, "name")`. Ids are append-only and never reused; a counter's name carries its owner
/// option's layer prefix (`qp.`). A removed counter's row is deleted here and its id moves to the
/// library's tombstone table. Tag names are never reused.

// clang-format off
#define HVEN_EXPERIMENTAL_COUNTER_KEYS(X)                                                          \
    X(QpWitnessColumnLocalPasses, 1, "qp.witness_column_local_passes") \
    X(QpWitnessExactPasses, 2, "qp.witness_exact_passes") \
    X(QpWitnessFloorPasses, 3, "qp.witness_floor_passes") \
    X(QpWitnessComponentOnlyK4, 4, "qp.witness_component_only_k4") \
    X(QpWitnessComponentOnlyK8, 5, "qp.witness_component_only_k8") \
    X(QpWitnessComponentOnlyK16, 6, "qp.witness_component_only_k16") \
    X(QpWitnessComponentOnlyKinf, 7, "qp.witness_component_only_kinf") \
    X(QpWitnessRowlessRefusals, 8, "qp.witness_rowless_refusals") \
    X(QpWitnessRefusals, 9, "qp.witness_refusals") \
    X(QpWitnessSizeSkips, 10, "qp.witness_size_skips") \
    X(QpWitnessNumericalSkips, 11, "qp.witness_numerical_skips") \
    X(QpWitnessSignRefusals, 12, "qp.witness_sign_refusals") \
    X(QpWitnessBoundSignFlips, 13, "qp.witness_bound_sign_flips") \
    X(QpWitnessDataHalfRefusals, 14, "qp.witness_data_half_refusals") \
    X(QpWitnessScaleFloorBinds, 15, "qp.witness_scale_floor_binds") \
    X(QpWitnessScaleRelativeStationarityRefusals, 16, "qp.witness_scale_relative_stationarity_refusals") \
    X(QpWitnessScaleRelativeSignRefusals, 17, "qp.witness_scale_relative_sign_refusals") \
    X(QpWitnessScaleRelativeWitnessed, 18, "qp.witness_scale_relative_witnessed") \
    X(QpWitnessFactorizations, 19, "qp.witness_factorizations") \
    X(QpWitnessFactorizationWork, 20, "qp.witness_factorization_work") \
    X(QpWitnessReads, 21, "qp.witness_reads") \
    X(QpWitnessRoundingExcusedPasses, 22, "qp.witness_rounding_excused_passes") \
    X(QpWitnessMagnitudeDependentPasses, 23, "qp.witness_magnitude_dependent_passes") \
    X(QpWitnessCleanPasses, 24, "qp.witness_clean_passes") \
    X(QpWitnessContractErrors, 25, "qp.witness_contract_errors") \
    X(QpWitnessExitDataHalfRefusals, 26, "qp.witness_exit_data_half_refusals") \
    X(QpDeadEndFarkasCertificates, 27, "qp.dead_end_farkas_certificates") \
    X(QpDeadEndUncertifiedViolations, 28, "qp.dead_end_uncertified_violations") \
    X(QpProbeUnverifiedRestores, 29, "qp.probe_unverified_restores") \
    X(QpAscentSaddleRides, 30, "qp.ascent_saddle_rides") \
    X(QpAscentRefusals, 31, "qp.ascent_refusals") \
    X(QpRowAccuracyPolishOpens, 32, "qp.row_accuracy_polish_opens") \
    X(IpmUntestedStepCommits, 33, "ipm.untested_step_commits") \
    X(IpmLineSearchExhaustedLadders, 34, "ipm.line_search_exhausted_ladders") \
    X(IpmLineSearchRungsTested, 35, "ipm.line_search_rungs_tested") \
    X(IpmLineSearchAlphaMinExits, 36, "ipm.line_search_alpha_min_exits") \
    X(IpmLineSearchFailureExits, 37, "ipm.line_search_failure_exits") \
    X(IpmLineSearchTinySteps, 38, "ipm.line_search_tiny_steps") \
    X(IpmLineSearchWatchdogSteps, 39, "ipm.line_search_watchdog_steps") \
    X(IpmLineSearchSoftSteps, 40, "ipm.line_search_soft_steps") \
    X(IpmAcceptanceFreeMuResets, 41, "ipm.acceptance_free_mu_resets") \
    X(IpmCurvatureTests, 42, "ipm.curvature_tests") \
    X(IpmCurvatureTestFailures, 43, "ipm.curvature_test_failures") \
    X(IpmCurvatureTestsUnknownPivots, 44, "ipm.curvature_tests_unknown_pivots") \
    X(IpmSecondOrderCorrectionsAccepted, 45, "ipm.second_order_corrections_accepted") \
    X(IpmStepRefinementSolves, 46, "ipm.step_refinement_solves") \
    X(IpmStepReanalyses, 47, "ipm.step_reanalyses") \
    X(SqpBoxProjectedSteps, 48, "sqp.box_projected_steps") \
    X(SqpBoxProjectionPeakChangeEps, 49, "sqp.box_projection_peak_change_eps") \
    X(SqpBoxProjectionRefusedSteps, 50, "sqp.box_projection_refused_steps") \
    X(SqpBoxProjectionConvergedSteps, 51, "sqp.box_projection_converged_steps") \
    X(SqpRepeatedQpEnds, 52, "sqp.repeated_qp_ends") \
    X(SqpUnjudgedQpListPeak, 53, "sqp.unjudged_qp_list_peak") \
    X(SqpStandingPriceFits, 54, "sqp.standing_price_fits") \
    X(SqpStandingPriceFitAdoptions, 55, "sqp.standing_price_fit_adoptions")
// clang-format on
