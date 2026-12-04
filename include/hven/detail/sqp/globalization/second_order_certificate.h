// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// second_order_certificate.h -- the second-order NECESSARY condition a restoration
// certificate of local infeasibility must pass before it is certified (ainf-fix, ruling
// C783). Defined in src/sqp/globalization/second_order_certificate.cpp; the design
// note is docs/notes/2026-12-ainf-second-order-certificate.md.
//
// THE CLAIM BEING CHECKED. A certified kInfeasible says the restored point x is a local
// minimizer of the violation
//
//     h(x) = ||cE(x)||_1 + sum_j max(0, cI_j(x))     over  l <= x <= u,
//
// and the restoration sub-solve's kOptimal establishes only first-order stationarity.
// h is piecewise smooth (a polyhedral function of c), so its second-order necessary
// condition is read on the CRITICAL CONE of the l1 feasibility problem the restoration
// phase actually solves (RestorationModel, whose slack columns make MFCQ hold
// everywhere). With the sub-solve's stationary prices (lambda_e in [-1, 1], lambda_i in
// [0, 1], z = J^T lambda), classify at x:
//
//   violated row (|cE_k| or cI_j > tol)   smooth, selector sign(c); no cone constraint
//   inactive inequality (cI_j < -tol)     absent
//   kink row (|c| <= tol), price strictly inside its interval   STRONG:  a.d = 0
//   kink row at an interval end (lambda = +1: a.d >= 0; -1: a.d <= 0; mu = 0: b.d <= 0;
//                                mu = 1: b.d >= 0)              WEAK (one-sided)
//   active bound with a price (|z_i| above a column-relative margin), or a fixed
//   variable                                                    STRONG:  d_i = 0
//   active bound at zero price                                  WEAK:    d_i into the box
//
// That is exactly {d : h'(x; d) = 0, d feasible for the box}: every term of h'(x; d)
// minus its stationarity combination is >= 0 and vanishes on these conditions. The
// curvature read along d is d' (sum_k m_k grad^2 c_k) d with m = the selectors on
// violated rows and the prices on kink rows -- the Hessian of the restoration
// Lagrangian's x-block (the slacks enter linearly). On a kink row with a.d = 0 the true
// second-order term of |c_k| is |q_k| >= lambda_k q_k, so a single multiplier's
// curvature is a LOWER bound on h's: negative curvature is evidence, never proof. The
// proof is the second half of the test.
//
// THE TEST. (1) Negative curvature: a d in the cone with d'Hd <= -tau ||d||^2, tau =
// kSecondOrderCurvatureRel * ||H|| -- a zero or rounding-level curvature never counts.
// (2) A REALISED decrease of the true h along d: at the step t_s whose predicted
// second-order decrease is kSecondOrderProbeFraction * h(x), h must fall by at least a
// quarter of that (locality: a decrease arbitrarily close to x is what refutes local
// minimality), and the step taken is the largest doubling of t_s that keeps an
// Armijo-like decrease. Only (1) AND (2) refute the certificate. A genuine nonsmooth
// minimum (LEWISPOL-like) can pass (1) on one multiplier and never (2).
//
// THE LINEAR ALGEBRA. Exact second derivatives: H is assembled once, the face's reduced
// KKT matrix [H/s + tau_rel I, A'; A, -delta I] (A = the held rows, unit-normalized, s
// = ||H||max) is factored once through hven::linear and its inertia read: n_neg - |A|
// is the number of reduced eigenvalues below -tau (the -delta block keeps that count
// right when A is rank deficient). A direction then comes from projected CG with
// negative-curvature detection (Gould-Hribar-Nocedal; the projector [I A'; A -delta I]
// is a second hven::linear factorization, only when A is nonempty), Hessian-vector
// products from the assembled H. Quasi-Newton mode: the QN matrix is positive definite
// by construction and cannot detect negative curvature, so H is never assembled; the
// projected CG itself is the detector, with forward differences of J(x)'m as the
// products. No dense eigen-decomposition anywhere.
//
// FACES. The first face holds the strong rows only (the cone's span). A direction that
// violates held-out weak rows on both signs adds the violated ones and the face shrinks,
// at most kSecondOrderMaxFaceRounds times; under exact derivatives a face whose inertia
// shows no negative curvature ends the search (smaller faces are subspaces of it).

#include <hven/core/types.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/sqp/nlp_eval.h>

namespace hven::detail {

/// Reduced curvature must be at most -kSecondOrderCurvatureRel * ||H|| (max entry under
/// exact derivatives; the largest ||Hp|| / ||p|| a product has shown under differences).
inline constexpr double kSecondOrderCurvatureRel = 1e-6;

/// The locality probe's predicted second-order decrease, as a fraction of h(x).
inline constexpr double kSecondOrderProbeFraction = 1e-8;

/// A price this close to its interval's end (lambda_e in [-1, 1], lambda_i in [0, 1]), or
/// a bound price below this fraction of the column's attainable gradient, is at the end.
inline constexpr double kSecondOrderPriceMargin = 1e-6;

/// Face rounds (each at most two factorizations) and CG steps per start, three starts.
inline constexpr int kSecondOrderMaxFaceRounds = 4;
inline constexpr int kSecondOrderCgMaxIter = 50;
inline constexpr int kSecondOrderCgStarts = 3;

/// What the second-order check concluded at a would-be certificate.
enum class SecondOrderVerdict {
    kPasses,       ///< No curvature below -tau on the cone found: the certificate stands.
    kEscape,       ///< Negative curvature AND a realised local decrease: refuted.
    kNoDecrease,   ///< Negative curvature on one multiplier, no realised decrease: stands.
    kInconclusive, ///< A factorization's evidence was unclean, an evaluation failed, or
                   ///< the inertia showed negative curvature CG did not find: stands.
};

struct SecondOrderCheckInput {
    const NlpModel *model = nullptr; ///< The restoration's parent model, caller units.
    Vec x;                           ///< The restored point (in the box).
    Vec lambda_e, lambda_i;          ///< The sub-solve's row prices, model rows.
    Vec z;                           ///< The sub-solve's x-block bound prices (z = J'lambda).
    double feas_tol = 0.0;           ///< Row / bound activity tolerance.
    bool exact_hessian = true;       ///< false: differences of J'm, H never assembled.
    /// The model's rows and Jacobians at x when the caller already holds them (only ce, ci,
    /// Je, Ji are read); null: the check evaluates them (one full evaluation).
    const NlpEval *at_x = nullptr;
};

struct SecondOrderCheckResult {
    SecondOrderVerdict verdict = SecondOrderVerdict::kPasses;
    Vec x_escape;             ///< kEscape only: the lower-violation point.
    double h0 = 0.0;          ///< h at the input point.
    double h_escape = 0.0;    ///< kEscape: h at x_escape.
    double curvature = 0.0;   ///< d'Hd of the unit direction tried (0 if none).
    Index face_dim = 0;       ///< n - |held rows| of the last face examined.
    Index factorizations = 0; ///< hven::linear numeric factorizations.
    Index hv_products = 0;    ///< Hessian-vector products (assembled or differenced).
    Index full_evals = 0;     ///< Rows AND Jacobians at the input point (0 or 1).
    Index value_evals = 0;    ///< Row values only: the line search's evaluations.
    Index hessian_evals = 0;  ///< Model Hessian evaluations (0 or 1).
    /// Jacobians only, one per differenced product (kLbfgsDamped): they read no rows, so the
    /// driver charges them to no row-query counter (hv_products shows them).
    Index difference_jacobian_evals = 0;
};

/// @brief The second-order check of a restoration certificate (file note). Never throws
/// on a model failure: an evaluation that throws or returns a non-finite value makes the
/// verdict kInconclusive (or ends the line search), never kEscape.
/// @throws std::invalid_argument on a null model or mis-sized input.
SecondOrderCheckResult check_restoration_second_order(const SecondOrderCheckInput &in);

/// @brief h(x) = ||cE||_1 + sum max(0, cI) of @p model at @p x (one row evaluation);
/// +inf when an evaluation throws or is not finite.
double restoration_violation_l1(const NlpModel &model, const Vec &x);

} // namespace hven::detail
