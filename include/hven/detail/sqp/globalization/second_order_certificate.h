// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// second_order_certificate.h -- the second-order check of a point at which the restoration phase
// converged and that still violates the constraints. Defined in
// src/sqp/globalization/second_order_certificate.cpp; the derivation is
// docs/notes/2026-12-ainf-second-order-certificate.md, which this note only summarizes.
//
// THE QUESTION. Is the restored point x a local minimizer of
//
//     h(x) = ||cE(x)||_1 + sum_j max(0, cI_j(x))     over  l <= x <= u ?
//
// The restoration sub-solve's kOptimal tests first-order stationarity only, to the phase's
// tolerance. The check runs only at a point that has already passed the first-order gate. It has
// no part in SolveResult::infeasibility_certified, which is a proof about the linearized
// constraints at x; that proof does not say that x is a local minimizer of h, also not where this
// check is kLimited, and a point that this check refutes is never certified.
//
// THREE SEPARATE QUESTIONS, and what each MODE verifies.
//  (i) REFUTE: along a critical direction d (h'(x; d) = 0, d feasible for the box), the
//      composite second directional derivative along the straight line
//          h''(x; d) = sum_viol sigma_k q_k + sum_{kink E, a.d = 0} |q_k|
//                      + sum_{kink E, a.d != 0} sign(a.d) q_k
//                      + sum_{kink I, b.d = 0} max(0, q_k) + sum_{kink I, b.d > 0} q_k,
//      q_k = d' grad^2 c_k d.
//      EXACT second derivatives: q_k from the model's Hessian (the violated rows' sum from one
//      evaluation with multipliers sigma, each kink row from its own with a unit multiplier,
//      objective weight 0). h''(x; d) < 0 on a critical d PROVES x is not a local minimizer;
//      three shrinking probes of the true h guard against evaluation noise only.
//      Where the multiplier leaves a slope (kMultiplierInconsistent, kSlopeAboveTolerance) the
//      cone made from it is not the critical one: h can fall along d to first order already, so
//      only the evaluated lower point is claimed.
//      DIFFERENCED (quasi-Newton): q_k from one forward difference of the Jacobian, whose
//      truncation error has no a-priori bound. Confirmed by three shrinking probes inside a
//      capped local radius agreeing with the reading, what is verified is exactly: a strictly
//      lower-violation point exists within the local radius of the point, confirmed at three
//      shrinking scales. Nothing about local minimality is claimed in this mode.
//  (ii) PASS: the single-multiplier reduced Hessian
//      H = sum_k m_k grad^2 c_k (m: selectors on violated rows, the phase's prices on kink rows)
//      has no eigenvalue below the stated tolerance on the critical cone C, found by an
//      EXHAUSTIVE search (exact second derivatives only). Since m is a stationary multiplier and
//      d'Hd <= h''(x; d) for every critical d, it implies the second-order necessary condition
//      max over the multiplier set to that tolerance. A cone of DIMENSION 0 (the strong rows have
//      full rank n) passes in BOTH modes: it is a first-order fact -- the exact Jacobian and the
//      multipliers, no second derivative -- and the condition holds vacuously. Above the dense
//      bound it is shown by an inertia count: no singular value of the unit rows is below 1e-5.
//      Otherwise differenced mode NEVER passes on a curvature search: a symmetric difference bias
//      can erase true curvature, so a search that finds nothing is LIMITED.
//  H only GENERATES candidate directions; it never decides a refutation.
// (iii) THE ARC, exact mode only, and only where (i) and (ii) leave the check without an answer: a
//      row held on its kink can curve away from every straight line although h falls along
//      x + t d + t^2/2 w, which bends back onto the kink. For each candidate direction d the w
//      with the least second derivative of h is computed from the phase's prices (some price with
//      no negative curvature along d excludes every such arc). Then h is EVALUATED at one point of
//      the arc within the local radius, and at shorter ones if need be: a fall larger than the
//      rounding of h at the two points refutes. That evaluation is the whole claim.
//      It costs one or two decompositions per direction, one Hessian per row (within
//      kSecondOrderMaxCurvatureEvals) and the evaluations of the escape; a check that answers
//      without it does none of this.
//
// TIERS. n <= kSecondOrderDenseMaxN (the SQP's dense threshold): rank-revealing SVD of the
// strong rows, the explicit reduced operator, its full eigen-decomposition, and every face of
// C (both branches of every weak row) enumerated up to kSecondOrderMaxFaces; a pass to the
// eigen-solver's tolerance max(64 n eps ||H||_F, ||H - H'||_F). Above it: the sparse path
// through hven::linear. First the reduced KKT inertia on the cone's span: with exactly as many
// negative pivots as held rows, whatever their rank, it passes to the shifted tolerance
// kSecondOrderLargeShiftRel * max|H_ij|; nothing else in this tier passes on curvature.
// Otherwise a search: Lanczos on the projected operator, the projection by conjugate gradients
// with the factors of [I A'; A -delta I] as preconditioner (rows A of any rank), every direction
// verified. The search refutes or ends kLimited.
//
// OUTCOMES. kPassed (to the stated tolerance: exact only, or a cone {0} in either mode): the
// second-order necessary condition holds at x, over the rows violated or active there, whose
// multiplier is stationary to stationarity_tol (above it the check still searches and can refute,
// but ends kLimited, kSlopeAboveTolerance); it does not say that no curve from x lowers h.
// kRefuted: a point of lower h was found by evaluation, x_escape (exact: along a straight line or
// an arc; differenced: verified as above). It is taken because it is lower; that can happen at a
// strict local minimizer of h whose slope is below the tolerance. kLimited (neither, by the
// check's own bounds: only the first-order test stands, and the result says so; not even that where
// the multipliers are not stationary, kMultiplierInconsistent, and the solve then gives no word),
// and kStopped (a
// work, time or stop limit, already in force at entry or arriving later, honoured before an
// operation: no verdict). A limit arriving DURING the operation that completes a verdict leaves
// that verdict standing. A check that cannot evaluate the model (kLimited with kEvaluationFailed)
// gives no word either: the solve ends as an evaluation failure.

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/kkt/dense_selection.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/sqp/nlp_eval.h>

namespace hven::detail {

/// The dense tier's dimension bound: the SQP's dense KKT selection threshold
/// (detail/kkt/dense_selection.h), reused so "small" means one thing in the engine.
inline constexpr Index kSecondOrderDenseMaxN = kSqpDenseSelectionThreshold;

/// A row price within this of its interval's end, or a bound price at most this fraction of
/// the column's attainable gradient, is classified at the end (the WEAK, larger cone).
inline constexpr double kSecondOrderPriceMargin = 1e-6;
/// Singular values at most this fraction of the largest are dependent (a LOOSE rank, which
/// can only enlarge the cone).
inline constexpr double kSecondOrderRankRel = 1e-10;
/// A unit weak row w admits a unit direction d when w.d <= this; |a.d| <= this (unit a) is
/// on the row's face.
inline constexpr double kSecondOrderConeTol = 1e-9;
/// A candidate's composite curvature must be below -this * sum_k |q_k| (plus the rounding or
/// difference error bound) to be tried: cancellation-relative, so column-scale invariant.
inline constexpr double kSecondOrderCompositeRel = 1e-6;
/// Dense tier: faces (each one SVD and one eigen-decomposition) and candidate directions
/// (each one Jacobian evaluation) per check.
inline constexpr int kSecondOrderMaxFaces = 64;
inline constexpr int kSecondOrderMaxCandidates = 8;
/// Exact mode: model Hessian evaluations the decision curvatures may take per check (the violated
/// rows' sum, plus one per kink row that enters h''): the dense bound plus one, so the exact path
/// never spends more curvature callbacks than the differenced dense generator does columns.
/// Needing more is kLimited (kCurvatureEvalBound).
inline constexpr Index kSecondOrderMaxCurvatureEvals = kSecondOrderDenseMaxN + 1;
/// Large tier: the inertia shift as a fraction of max |H_ij| (above the backends' own pivot
/// perturbation threshold, so a clean factorization stays clean), Lanczos steps, faces.
inline constexpr double kSecondOrderLargeShiftRel = 1e-6;
/// Large tier: the inertia matrix's (2,2) block -delta I (design note 5, large tier, step 2).
inline constexpr double kSecondOrderLargeKktDelta = 1e-4;
inline constexpr int kSecondOrderLanczosMax = 80;
inline constexpr int kSecondOrderLargeMaxFaces = 3;
/// The probes' local radius, in units of 1 + ||x||_inf (engine column metric), and the
/// factor by which the predicted decrease must dominate the stated remainder.
inline constexpr double kSecondOrderProbeRadiusRel = 1e-1;
inline constexpr double kSecondOrderRemainderFactor = 16.0;
/// A coordinate whose stationarity residual exceeds this fraction of its attainable gradient (plus
/// the stationarity tolerance) makes the multiplier unusable for a word: kLimited where the search
/// finds nothing. It searches all the same: a lower violation that it evaluates refutes. At one of
/// its bounds the residual is a slope that falls away from the bound; one that falls into it is the
/// bound's price.
inline constexpr double kSecondOrderMultiplierGross = 1e-3;
/// The arc: the changes of the held rows and prices per direction (at most twice the number of kink
/// rows and active bounds, and at most this), and the rounding of a computed row in units of the
/// sum of its terms' magnitudes.
inline constexpr std::size_t kSecondOrderArcMaxRounds = 64;
inline constexpr double kSecondOrderRowRounding = 0x1p-43;

enum class SecondOrderOutcome { kPassed, kRefuted, kLimited, kStopped };

/// Why a check is kLimited. Every one leaves the first-order certificate, except
/// kMultiplierInconsistent and kEvaluationFailed: with these the solve gives no word.
enum class SecondOrderLimitedReason {
    kNone,
    kNotExhaustive,          ///< large tier: no clean inertia proof of a pass (differences, or
                             ///< negative curvature whose direction left the cone)
    kEnumerationBound,       ///< dense tier: faces beyond kSecondOrderMaxFaces
    kUnconfirmed,            ///< negative curvature in the cone, no confirmed local decrease
    kNumerical,              ///< a decomposition, factorization or solve failed or was unclean
    kRankUnestablished,      ///< not given (the large tier takes held rows of any rank); the
                             ///< value keeps its number
    kMultiplierInconsistent, ///< the multiplier is not stationary to kSecondOrderMultiplierGross
                             ///< over the rows violated or active here: the point is not shown to
                             ///< be stationary for h, which is what the word says
    kEvaluationFailed,       ///< a model evaluation threw EvaluationError or was not finite, a
                             ///< derivative or the rows at a trial point: the solve ends as an
                             ///< evaluation failure, with no word
    kDifferencedNoProof,     ///< differenced mode, a cone of dimension > 0: the search found no
                             ///< negative curvature at the differencing resolution, which proves
                             ///< nothing (a cone {0} passes in both modes)
    kCurvatureEvalBound,     ///< exact mode: the decision curvatures need more than
                             ///< kSecondOrderMaxCurvatureEvals Hessian evaluations
    kSlopeAboveTolerance,    ///< the search found nothing, but over the rows violated or active
                             ///< here the multiplier is stationary only to
                             ///< kSecondOrderMultiplierGross, not to stationarity_tol: no pass
};

enum class SecondOrderTier { kDense, kLarge };

/// Which limit a kStopped check hit.
enum class SecondOrderLimit { kNone, kWork, kTime, kStop };

struct SecondOrderCheckInput {
    const NlpModel *model = nullptr; ///< The restoration's parent model, engine columns.
    Vec x;                           ///< The restored point (in the box).
    Vec lambda_e, lambda_i;          ///< The sub-solve's row prices, model rows.
    double feas_tol = 0.0;           ///< Row / bound activity tolerance (the phase's).
    double stationarity_tol = 0.0;   ///< The phase's stationarity tolerance (price floor).
    /// The caller's variable over the engine's, per column (> 0); null: the same. The slope of h
    /// that the outcome speaks of is held to stationarity_tol in the caller's columns; the
    /// directions, the bounds and the price floor stay in the engine's. A point that is not finite
    /// in the caller's columns has no value of h and no derivatives, whatever the model would
    /// answer there, so x_escape is finite in both. This is said of the points the check forms:
    /// that x itself is finite in the caller's columns is a precondition, not tested.
    const Vec *column_units = nullptr;
    bool exact_hessian = true; ///< false: differences of J'm, H never evaluated.
    int threads = 0;           ///< Applied to every decomposition and factorization.
    /// Decompositions + factorizations the check may still perform; empty: unlimited.
    std::optional<Index> factorizations_left;
    /// Polled once at entry (a limit then in force: kStopped, no work) and before every
    /// decomposition, product, evaluation and probe; empty: never stops.
    std::function<SecondOrderLimit()> poll;
    /// The model's rows and Jacobians at x when the caller already holds them (ce, ci, Je, Ji
    /// are read); null: the check evaluates them (one full evaluation, counted).
    const NlpEval *at_x = nullptr;
};

struct SecondOrderCheckResult {
    SecondOrderOutcome outcome = SecondOrderOutcome::kLimited;
    SecondOrderLimitedReason limited_reason = SecondOrderLimitedReason::kNone;
    SecondOrderLimit stopped_by = SecondOrderLimit::kNone;
    SecondOrderTier tier = SecondOrderTier::kDense;
    Vec x_escape;                     ///< kRefuted only: the lower-violation point.
    double h0 = 0.0;                  ///< h at the input point.
    double h_escape = 0.0;            ///< kRefuted: h at x_escape.
    double generator_curvature = 0.0; ///< d'Hd of the last candidate tried (unit d).
    double composite_curvature = 0.0; ///< h'' of the last candidate tried, straight or arc.
    double probe_step = 0.0;          ///< kRefuted: the smallest confirming probe step.
    double arc_fall = 0.0;            ///< kRefuted along an arc: the fall that decided, else 0.
    double arc_rounding = 0.0;        ///< The rounding of h at the two points of that fall.
    Index cone_dim = 0;               ///< dim of the cone's span: n - rank(strong rows). Large
                                      ///< tier: 0 where shown, else n - rows, a lower bound.
    Index faces = 0;                  ///< faces examined.
    Index candidates = 0;             ///< candidate directions given a composite reading.
    Index factorizations = 0;         ///< LAPACK decompositions + hven::linear factorizations.
    Index hv_products = 0;            ///< operator products (assembled or differenced).
    Index full_evals = 0;             ///< rows AND Jacobians at the input point (0 or 1).
    Index value_evals = 0;            ///< row values only: the probes and the escape search.
    Index hessian_evals = 0;          ///< model Hessian evaluations, attempted (the generator,
                                      ///< and exact mode's decision curvatures).
    Index jacobian_evals = 0;         ///< Jacobian-only evaluations, attempted (differences).
};

/// @brief The second-order check of a restoration certificate (file note). Never throws on a
/// model failure: an evaluation that throws EvaluationError or is not finite refutes nothing,
/// and where no lower point was established without it the outcome is kLimited
/// (kEvaluationFailed). An exception of any other type out of the model
/// propagates unchanged. A limit in force at entry (poll() not kNone, or
/// factorizations_left == 0) makes it kStopped with no callback or decomposition.
/// @throws std::invalid_argument on a null model or mis-sized input.
SecondOrderCheckResult check_restoration_second_order(const SecondOrderCheckInput &in);
/// @brief The same, into @p res, whose work counts are what the check had spent when an exception
/// leaves it.
void check_restoration_second_order(const SecondOrderCheckInput &in, SecondOrderCheckResult &res);

/// @brief h(x) = ||cE||_1 + sum max(0, cI) of @p model at @p x (one row evaluation);
/// +inf when an evaluation throws EvaluationError or is not finite.
double restoration_violation_l1(const NlpModel &model, const Vec &x);
/// @brief The same, with the rows that were read.
double restoration_violation_l1(const NlpModel &model, const Vec &x, Vec &ce, Vec &ci);

/// The large tier's differenced operator product (box_differenced_hv).
struct BoxDifferencedProduct {
    Vec hv;         ///< H v of v with its held coordinates zeroed; EMPTY when no step fits.
    double t = 0.0; ///< The step the difference points were formed with (0: v held entirely).
    int gradient_evals = 0; ///< Calls of the gradient callback: 0, 1 or 2.
    bool split = false;     ///< Some coordinate was differenced backward (two evaluations).
};

/// @brief The differenced-mode product H v of the large tier, every point inside [lo, up]
/// (v0.2.2). v is zeroed on the @p held coordinates first (they never reach the projected
/// operator; a projected vector carries only roundoff there). With t = @p t_scale / ||v||_inf,
/// shortened to half the larger room over |v_i| for any coordinate whose two-sided room is
/// under t |v_i|, a coordinate is FORWARD iff t |v_i| is within its room in the direction of
/// v_i, else BACKWARD (then t |v_i| is within the other room), and
///     H v ~ [g(x + t v_F) - g(x)] / t + [g(x) - g(x - t v_B)] / t,
/// one evaluation when v_B = 0. Each point is clamped onto the box, which moves a coordinate only
/// by the rounding of x_i +- t v_i. @p g0 is g(x); @p grad evaluates g (it may throw).
BoxDifferencedProduct box_differenced_hv(const Vec &x, const Vec &lo, const Vec &up,
                                         const std::vector<char> &held, const Vec &v,
                                         double t_scale, const Vec &g0,
                                         const std::function<Vec(const Vec &)> &grad);

} // namespace hven::detail
