// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <cmath>

#include <hven/sqp/sqp_options.h>

namespace hven::detail {

// Trust-region update constants of the SQP driver. Source: Conn, Gould &
// Toint, "Trust-Region Methods" (MPS-SIAM, 2000), Algorithm BTR and Table
// 6.1.1 -- eta_2, gamma_2, gamma_1 respectively. [KLV] states the RULE ("if
// the trust region is active at d then increase the radius", Algorithm 3) but
// no values, so these are ported rather than transcribed. See sqp_solver.h's
// RADIUS MANAGEMENT note for the full radius lifecycle.

/// rho = actual/predicted objective decrease at or above which an accepted step
/// counts as "very successful" and earns a larger radius.
inline constexpr double kTrGrowThreshold = 0.75;
/// The expansion factor, applied only when the radius was ACTIVE at the step
/// and capped at SqpOptions::trust_region_max.
inline constexpr double kTrGrowFactor = 2.0;
/// The contraction factor, applied on every kReject verdict. COUPLED to
/// funnel.h's kRestoreMinRejections -- see RADIUS MANAGEMENT.
inline constexpr double kTrShrinkFactor = 0.5;
/// The trust-region floor exit's noise test: a rejected step whose
/// predicted objective decrease is at most `kNoiseFloorFactor * eps * max(1, |f|)` promised
/// nothing the objective's rounding can resolve.
inline constexpr double kNoiseFloorFactor = 100.0;

/// SOLVES ON THE ACTIVE-SET KERNEL ALONE (SqpSolverImpl::kernel_alone) have two more radius rules,
/// feasibility_step_widens and resumed_radius.
///
/// The share of the promised fall of the violation that a relaxed step must reach to widen the
/// radius. Empirical.
inline constexpr double kOpenStepGrowShare = 0.75;
/// The least radius the main loop goes on with after a restoration, unless trust_region_max is
/// smaller. The value that FLT02, p. 57, gives as an example ("say") for its lower bound on the
/// radius an iteration starts with.
inline constexpr double kResumedRadiusFloor = 1e-4;

/// Whether a step accepted for feasibility with the radius active widens it. A step that meets the
/// rows of its subproblem does (the funnel method of KLV, Algorithm 3, widens after every accepted
/// step on the radius). A relaxed step that still misses rows (@p open) has no counterpart there:
/// it widens only if the linearization promised a fall of the violation, h_old - h_lin > 0, and the
/// violation fell by at least kOpenStepGrowShare of it. @p h_lin is read over every row; only an
/// open step reads it. An open step from an iterate whose rows are met to the tolerance in the
/// solver's units need promise no fall: a ladder offers it there for its objective promise alone.
inline bool feasibility_step_widens(bool open, double h_old, double h_lin, double h_new) {
    if (!open) {
        return true;
    }
    return h_old - h_lin > 0.0 && (h_old - h_new) / (h_old - h_lin) >= kOpenStepGrowShare;
}

/// The radius the main loop goes on with after a restoration phase that ended with @p phase_radius:
/// that radius, at least kResumedRadiusFloor and @p radius_min, at most @p radius_max, which holds
/// also where it is below the floor (as in KLV, whose phases share one radius).
inline double resumed_radius(double phase_radius, double radius_min, double radius_max) {
    return std::min(std::max({phase_radius, kResumedRadiusFloor, radius_min}), radius_max);
}

/// Whether an ACCEPTED step grows the radius under `rule`. `delta_finite` and `tr_binding` are the
/// radius being finite and active at the step; `failure_step` marks a failed subproblem's own step,
/// which never grows it. `pred_df`/`actual_df` are the predicted and actual objective decreases;
/// `feasibility_step` marks an accepted h-type step. Only the ratio test reads `pred_df`.
inline bool trust_region_grows(SqpTrustRegionGrowth rule, bool failure_step, bool tr_binding,
                               bool delta_finite, double pred_df, double actual_df,
                               bool feasibility_step) {
    if (failure_step || !tr_binding || !delta_finite) {
        return false;
    }
    const bool ratio = pred_df > 0.0 && actual_df >= kTrGrowThreshold * pred_df;
    switch (rule) {
    case SqpTrustRegionGrowth::kRatio:
        return ratio;
    case SqpTrustRegionGrowth::kRatioOrFeasibilityStep:
        return ratio || feasibility_step;
    case SqpTrustRegionGrowth::kAnyAccepted:
        return true;
    }
    return ratio;
}

/// Relative size below which an L-BFGS pair's step counts as zero, ||s||inf <= kZeroStepScale *
/// max(1, ||x||inf) (LbfgsDamped's zero_step_scale): a numerical-zero threshold, far tighter
/// than any convergence tolerance. The driver's own zero-step short-circuit (KLV Algorithm 2's
/// ||d|| = 0) is not this constant: it reads qp_no_motion_tol (qp_problem.h), the QP kernels'
/// no-motion tolerance (docs/migration-0.2.md, "Zero-step short-circuit").
inline constexpr double kZeroStepScale = 1e-12;

/// THE FAILED SUBPROBLEM'S STEP, its second gate
/// (SqpOptions::qp_failure_step): a step whose model predicts no decrease is
/// still judged when its trial violation is at most this fraction of the
/// iterate's -- a real infeasibility reduction, not a funnel-width one.
inline constexpr double kFailureStepViolationFactor = 0.5;

} // namespace hven::detail
