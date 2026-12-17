// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <cmath>

namespace hven::detail {

// Proximal primal-dual KKT regularization: constants and pure-logic helpers
// for the `proximal_regularization` inertia mode — an alternative to the
// classic on-demand inertia ladder.
//
// Instead of first attempting an unperturbed factorization every iteration and
// shifting only on wrong inertia, this mode carries a small persistent primal
// shift AND an always-on barrier-scaled dual shift into the base matrix, then
// lets the same ladder escalate on top when needed. (The classic ladder borrows
// the dual shift below on demand too — at most once per phase on the
// singularity signal — so its constants are shared by both modes; applying both
// shifts always-on in the base matrix is what is exclusive to this mode.)
//
// Numerical caveats every reader needs:
// - The negative sign on the constraint block is the augmented-system
//   convention (W + delta_w*I / -delta_c*I): it keeps one negative eigenvalue
//   per constraint row, so the target inertia count is unchanged, while making
//   a rank-deficient constraint Jacobian factorizable. The dual shift shrinks
//   to zero with mu and never masks non-convergence — convergence residuals
//   are read from raw evaluations, never from the shifted matrix.
// - Nested-restoration suppression: while a nested l1 restoration phase is
//   active the dual shift is NOT applied — elastic pivots already regularize
//   the constraint-row diagonals at magnitude ~1/mu, and the condensed elastic
//   step-recovery algebra assumes the (y,y) diagonal equals the elastic pivot
//   EXACTLY; stacking -delta_c would make recovered elastic steps inconsistent
//   with the solved system. The primal base shift stays on throughout (it
//   touches only the Hessian diagonal), as does the dual shift under the
//   proximal mode-switch restoration (same reasoning) — no slot conflict there.
// - Orthogonality to Pardiso static pivoting: the dual shift is a problem-level
//   constraint regularization; the static tiny-pivot perturbation is a
//   factorization-internal guard. Different failure modes; neither subsumes
//   the other; this mode does not adjust the pivot exponent.

/// @brief Floor for the persistent primal base shift rho_k, and its initial
/// value rho_0: the Cipolla–Gondzio regularization floor
/// (arXiv:2205.01775, eq. (19): rho = delta = max{1/max(|A|_inf,|H|_inf), 1e-10}).
inline constexpr double kProxRegFloor = 1.0e-10;

/// @brief Prefactor of the barrier-scaled dual shift
/// delta_c = kDualRegScale * mu^kDualRegExponent. Ipopt's
/// `jacobian_regularization_value` default.
inline constexpr double kDualRegScale = 1.0e-8;

/// @brief mu exponent of the dual shift — Ipopt's
/// `jacobian_regularization_exponent` default. delta_c therefore shrinks to
/// zero as mu -> 0.
inline constexpr double kDualRegExponent = 0.25;

/// @brief Barrier-scaled dual shift magnitude delta_c(mu). Returned as a
/// non-negative magnitude; the negative sign on the constraint block is
/// imposed by the KKT assembly.
inline double dual_regularization(double mu) {
    return kDualRegScale * std::pow(mu, kDualRegExponent);
}

/// Algorithm IC of Waechter & Biegler 2006 (Sec. 3.1), with Ipopt's PDPerturbationHandler defaults,
/// as the experimental key `ipm.published_inertia_correction` runs it: the first delta_w ever tried
/// (delta_w^0), the smallest and largest delta_w, the growth factors (bar kappa_w^+ while no
/// earlier shift exists, kappa_w^+ after) and the decay kappa_w^- applied to the last shift used.
inline constexpr double kIcDeltaFirst = 1.0e-4;
inline constexpr double kIcDeltaMin = 1.0e-20;
inline constexpr double kIcDeltaMax = 1.0e20;
inline constexpr double kIcGrowFirst = 100.0;
inline constexpr double kIcGrow = 8.0;
inline constexpr double kIcDecay = 1.0 / 3.0;

/// IC-2: the first delta_w of a correction, from the last delta_w a step used (0: none yet).
inline double ic_first_trial(double last) {
    return last == 0.0 ? kIcDeltaFirst : std::max(kIcDeltaMin, kIcDecay * last);
}

/// IC-4: the next delta_w after @p curr failed. Like Ipopt, the large factor also applies once the
/// trial has grown past 1e5 times the last shift used, so a correction that decayed toward
/// kIcDeltaMin climbs back in a bounded number of factorizations.
inline double ic_next_trial(double curr, double last) {
    return (last == 0.0 || 1.0e5 * last < curr) ? kIcGrowFirst * curr : kIcGrow * curr;
}

/// @brief The experimental `ipm.step_residual_test`'s constants: Ipopt's PDFullSpaceSolver
/// defaults (Waechter & Biegler 2006 Sec. 3.10). Refinement runs while the ratio
/// |K x - b|_inf / (|x|_inf + |b|_inf) exceeds kStepResidualRatioMax (residual_ratio_max), at
/// most kStepRefinementMax steps (max_refinement_steps); a ratio still above
/// kStepResidualRatioSingular (residual_ratio_singular) sends the matrix to a fresh analysis.
inline constexpr double kStepResidualRatioMax = 1.0e-10;
inline constexpr double kStepResidualRatioSingular = 1.0e-5;
inline constexpr int kStepRefinementMax = 10;

/// @brief Residual ratio ||K x - rhs|| / ||rhs|| above which a solve on a
/// dense-arm factorization is treated as a singular system: Ipopt's published
/// `residual_ratio_singular` option value (Waechter & Biegler 2006, sec. 3.1;
/// Ipopt options reference). Bunch-Kaufman counts a tiny pivot of a
/// numerically singular matrix as nonzero, so its inertia alone cannot flag one.
inline constexpr double kDenseResidualRatioSingular = 1.0e-5;

/// @brief Singular-system re-factorizations one dense-arm solve may take
/// before its result is used as it stands.
inline constexpr int kDenseSingularAttempts = 3;

/// The constant of the inertia-free curvature test (experimental key
/// `ipm.perturbed_pivot_curvature_test`): Chiang & Zavala 2016's alpha_d in Eq. (28), whose stated
/// default is 1e-12 (Sec. 5.1; Ipopt's neg_curv_test_tol, which implements the test, recommends
/// [1e-12, 1e-11]). Not scaled by the barrier parameter: the paper's "scale these parameters using
/// the barrier parameter" names no formula, and Ipopt applies the constant as is.
inline constexpr double kCurvatureTestKappa = 1.0e-12;

/// @brief One decay step of the persistent primal base shift toward its floor:
/// rho_{k+1} = max(kProxRegFloor, applied_total * decr).
///
/// @param applied_total The primal shift actually carried by the factorization
///   this iteration — rho_k alone when the base attempt sufficed, or rho_k
///   plus the last successful ladder delta when the ladder fired — so the
///   decayed total successful shift persists into the next iteration.
inline double prox_reg_decay(double applied_total, double decr) {
    return std::max(kProxRegFloor, applied_total * decr);
}

} // namespace hven::detail
