// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental option keys' identities: one X-macro row per live key.
///
/// EXPERIMENTAL SURFACE: every key listed here may change or be removed in any release, a patch
/// included (docs/stability.md). This header defines nothing but the macro, so library code can
/// expand it without defining a tag type; callers name keys through <hven/experimental/options.h>.
///
/// `X(Tag, id, "name", Type)`. Ids are append-only and never reused. A removed key's row is
/// deleted here and its id moves to the library's tombstone table; a retyped key gets a new row
/// with a new id AND a new tag name. Tag names are never reused.

// clang-format off
#define HVEN_EXPERIMENTAL_OPTION_KEYS(X)                                                           \
    X(QpStationarityWitnessReading, 1, "qp.stationarity_witness_reading", bool)            \
    X(QpConvergedRefinement, 2, "qp.converged_refinement", bool)                          \
    X(QpStrictRowCertificate, 3, "qp.strict_row_certificate", bool)                        \
    X(IpmLineSearchAlphaMin, 7, "ipm.line_search_alpha_min", bool)                         \
    X(IpmAcceptanceResetOnFreeMu, 8, "ipm.acceptance_reset_on_free_mu", bool)              \
    X(IpmPerturbedPivotCurvatureTest, 9, "ipm.perturbed_pivot_curvature_test", bool)       \
    X(IpmBarrierModelSlope, 10, "ipm.barrier_model_slope", bool)                           \
    X(IpmUnitMultiplierStart, 11, "ipm.unit_multiplier_start", bool)                       \
    X(IpmFreeMuSigmaMin, 12, "ipm.free_mu_sigma_min", double)                              \
    X(IpmSlackMultiplierClamp, 13, "ipm.slack_multiplier_clamp", bool)                     \
    X(IpmPrimalDivergenceTest, 14, "ipm.primal_divergence_test", bool)                     \
    X(IpmUndampedBoundMultiplierStep, 15, "ipm.undamped_bound_multiplier_step", bool)      \
    X(IpmSlackResetRule, 16, "ipm.slack_reset_rule", Index)                                \
    X(IpmMonotoneBarrier, 17, "ipm.monotone_barrier", bool)                                \
    X(IpmPublishedInertiaCorrection, 18, "ipm.published_inertia_correction", bool)         \
    X(IpmRelaxInequalityRows, 20, "ipm.relax_inequality_rows", bool)                       \
    X(IpmGradientScaling, 21, "ipm.gradient_scaling", bool)                                \
    X(SqpTrustRegionShrinkToStep, 22, "sqp.trust_region_shrink_to_step", bool)             \
    X(IpmPublishedMultiplierEstimate, 23, "ipm.published_multiplier_estimate", bool)       \
    X(IpmStepResidualTest, 25, "ipm.step_residual_test", bool)                             \
    X(QpRestoreFaceBeforePricing, 26, "qp.restore_face_before_pricing", bool)              \
    X(IpmFilterAugmentAboveThetaMin, 27, "ipm.filter_augment_above_theta_min", bool)       \
    X(SqpCertifySecondOrder, 28, "sqp.certify_second_order", bool)                         \
    X(SqpRelativeOptimalityTest, 29, "sqp.relative_optimality_test", bool)                 \
    X(SqpActiveSetKernel, 30, "sqp.active_set_kernel", bool)                               \
    X(IpmViolationLimitFactor, 31, "ipm.violation_limit_factor", double)               \
    X(SqpFirstViolationLimit, 32, "sqp.first_violation_limit", double)                     \
    X(SqpEstimateInitialMultipliers, 33, "sqp.estimate_initial_multipliers", bool)
// clang-format on
