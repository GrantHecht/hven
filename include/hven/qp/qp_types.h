// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

#include <Eigen/Dense>
#include <Eigen/SparseCore>

#include <hven/core/solver_counters.h>
#include <hven/core/solver_status.h>
#include <hven/core/types.h>

namespace hven {

// This header defines no type alias: code in hven that says `Index`
// resolves to hven::Index by ordinary enclosing-namespace lookup -- same
// spelling at every call site, one type, one vocabulary. The identity pin
// below is the compile-time proof that this is sound on every supported
// target rather than merely convenient: it fires if hven::Index is ever moved
// back off Eigen's index type, which is precisely the change that would
// re-split this layer's vocabulary on Apple (where std::int64_t is `long long`
// and std::ptrdiff_t is `long` -- distinct types of the same width, measured
// on CI) without touching a line of SQP code.
static_assert(std::is_same_v<Eigen::Index, hven::Index>,
              "hven::Index must BE Eigen::Index: the SQP layer spells its index type "
              "`Index` and relies on that resolving to ONE type on every target. On Apple "
              "arm64 std::int64_t (long long) and std::ptrdiff_t (long) are distinct types "
              "-- which is why this is pinned rather than "
              "assumed (see hven/core/types.h).");

// Guards the backend handoff: the sparse matrices this layer builds and hands
// to the backends are hven::SpMatRM, and their storage index must stay `int`.
static_assert(std::is_same_v<hven::SpMatRM::StorageIndex, int>,
              "hven::SpMatRM's storage index must stay 32-bit: the sparse backends are built "
              "against int indices and hven hands these arrays over with no reindexing pass "
              "(hven/core/types.h; hven/detail/linear/pardiso_session.h).");

/// @brief Per-variable bound state in the working set.
enum class BoundState {
    kFree = 0,
    kAtLower = 1,
    kAtUpper = 2,
    kFixed = 3,
};

/// @brief Selects which linear-algebra path the QP engine uses to solve each
/// working set's KKT system: kRefactorize re-derives and refactorizes a
/// bound-eliminated K (kkt_assembly.h's assemble_kkt) from scratch at every
/// working-set change; kSchurBorder (the default) holds one persistent
/// full-variable K0 and represents working-set changes as Schur-complement
/// borders (schur_complement.h). Border mode is cheaper on the box-shaped
/// trust-region case that motivated it, and the two paths are held
/// observationally equivalent over the whole fixture set by dedicated tests;
/// kRefactorize remains selectable and stays the equivalence oracle — every
/// border-mode battery is checked against IT, not the other way around.
///
/// Equivalence scoping callout: "convex H" alone is NOT enough for the two
/// modes to return the same POINT (a real fixture walked into this). Where H
/// is convex but NOT strictly convex the optimal set is a FACE, and a bordered
/// full-variable K0 versus a bound-eliminated K legitimately return different,
/// equally optimal points of it — up to the primal_regularization the engine adds,
/// which makes the solved system formally strictly convex and the selected
/// point undetermined at O(delta) — after which the driver follows different
/// trajectories (visible as a status difference only under a too-small
/// budget). Read the equivalence claim as "the same optimal VALUE, and the
/// same point wherever that point is unique". Every cross-mode battery solves
/// a strictly convex H and is unaffected. The claim is scoped to those
/// batteries: outside them, at a `dual_regularization` above the driver's own schedule, the
/// two modes can DISAGREE on a verdict (a dedicated test pins one such cell as a
/// walk-trajectory residue). At a would-be-kInfeasible dead end
/// reached by EITHER PATH the closed face is refined, against the same row-unit
/// target and under the same closed-or-nothing rule, so neither mode can
/// out-refine the other there — including the border-mode iterations a fallback
/// or the latch serves from the elimination path. WHAT IS NOT SYMMETRIC IS THE COST: the
/// border twin re-forms its system through the Schur complement it already
/// holds, while the eliminated twin reuses the incumbent factorization only
/// while the working set has not moved since the candidate solve, and buys a
/// factorization plus a symbolic analysis when it has (walk_engine.h section 5,
/// and both refine_*_for_verdict declarations).
enum class QpWorkingSetAlgebra {
    kRefactorize,
    kSchurBorder,
};

/// @brief QP solver options.
///
/// Member comments are generated from `HVEN_QP_OPTIONS_FIELDS`; edit the table.
struct QpOptions {
    /// Primal regularization magnitude on the (1,1) block of the walk's KKT matrix, centred at the
    /// iterate. 0 is a real setting (no regularization).
    ///
    /// Primal regularization magnitude, baked onto the regularized diagonal of
    /// K0 by assemble_kkt_core: thickens the (1,1) block so the solved system
    /// is formally strictly convex. Finite and >= 0; 0 is a REAL SETTING
    /// ("no regularization on this block"), not a sentinel.
    ///
    /// Not free: its price is a footprint on what the solve can claim
    /// (~|g|/primal_regularization bounds how far a free variable can run in ONE STEP
    /// before it reads as an unbounded artifact — see walk_engine.h's
    /// unbounded_artifact_threshold, written in terms of this field).
    ///
    /// THE TERM IS CENTRED AT THE ITERATE, not at the origin: the EQP
    /// minimises (primal_regularization/2)||x_F - x_k,F||^2 rather than
    /// (primal_regularization/2)||x_F||^2 (eqp_solve.h states the system and
    /// why). So the bound above is on the STEP, and the engine's runaway guard
    /// is asked on the ITERATE and on the ridge scale, not on the step, on every
    /// moving pass (walk_engine.h section 5). Centring at 0 would bound the
    /// absolute size of a free variable on a flat face, but would make the
    /// ordinary step ASCEND the objective there.
    ///
    /// Validated at solve start (QpEngine::solve throws std::invalid_argument
    /// otherwise): a NaN burned the entire minor budget returning a NaN
    /// iterate; a negative produced spurious failures up to a confident
    /// kInfeasible on a feasible subproblem; +inf put an infinite diagonal in the
    /// KKT matrix.
    double primal_regularization = 1e-8;

    /// Dual regularization magnitude on the (2,2) block, so an over-determined working set stays
    /// solvable. 0 is a real setting.
    ///
    /// Dual regularization magnitude, baked onto the regularized (2,2) block so
    /// an over-determined working set stays solvable. Same domain, same
    /// validation, same 0-is-real caveat as primal_regularization; its footprint is
    /// dual_regularization*|lambda| on a row residual (walk_engine.h's row_tolerance).
    double dual_regularization = 1e-8;
    /// The QP's own feasibility tolerance. Its terminal certificate reads rows at 10x and
    /// complementarity at 100x it; at the defaults each is at most a tenth of the SQP tolerance it
    /// serves. Loosening it weakens the QP's certificates (and the SQP's acceptance bound for an
    /// inexact answer, max(certificate tolerance, 0.1 x the SQP tolerance)); the NLP's claims stay
    /// guarded by the NLP test, its dual-sign conjunct included. Not validated against the SQP
    /// tolerances and not derived from them. Finite and > 0: a QP solve refuses any other value.
    double feasibility_tol = 1e-9;
    /// The QP's own optimality tolerance. The certificate reads stationarity and multiplier signs
    /// at 10x it; the same note as `qp.feasibility_tol` applies. Finite and > 0: a QP solve refuses
    /// any other value.
    double optimality_tol = 1e-9;

    /// Minor-iteration cap for one QP solve. Unset derives the cap from the subproblem's size; an
    /// engaged value is an absolute cap.
    ///
    /// Minor-iteration cap for ONE QP solve. Empty (the default) derives the cap
    /// from the subproblem's own size,
    ///     max(kQpMaxIterFloor, kQpMaxIterCoeff * (n + mi + #bounded)),
    /// see walk_engine.h's detail::effective_qp_max_iter; an engaged value is an
    /// explicit, absolute cap that wins at any size and must be >= 1.
    ///
    /// The derived default exists because the minors one subproblem needs grow
    /// with its constraint count, so any fixed constant is eventually below
    /// demand. A capped subproblem is an honest failure (QpStatus::kIterationLimit with
    /// minor_iters == the effective cap); raising the cap only stops refusing
    /// subproblems that were going to finish.
    ///
    /// The active-set QP kernel (`experimental.sqp.active_set_kernel`) derives the cap
    /// in the same way. It can solve a subproblem a second time under the same cap, where
    /// the first answer is worse than no step, and it spends at most half of a cap on the
    /// search for a feasible point.
    std::optional<Index> max_iterations;
    /// Largest Schur-complement border the walk admits before it refactorizes. 0 refactorizes on
    /// every working-set change. >= 0: the walk refuses a negative value.
    Index max_schur_border_dimension = 128;
    /// Ceiling on the Schur border's condition estimate; beyond it the walk refactorizes. Finite
    /// and >= 1: the walk refuses any other value.
    double schur_condition_max = 1e9;
    /// How the walk updates its factorization when the working set changes.
    QpWorkingSetAlgebra working_set_algebra = QpWorkingSetAlgebra::kSchurBorder;

    /// l-infinity trust-region radius about the solve's start point, fixed for the engine's
    /// lifetime. +inf disables it exactly.
    ///
    /// l-infinity trust-region radius Delta, applied about the SOLVE'S OWN
    /// start point x0 (there is no separate configurable center — see
    /// walk_engine.h's "Section 6"): effective bounds lo_eff = max(lower, x0 -
    /// Delta), up_eff = min(upper, x0 + Delta) are computed once at the top of
    /// solve() and used in place of lower/upper for the rest of that solve.
    /// Default +inf disables the feature exactly (lo_eff == lower, up_eff ==
    /// upper; the engine takes a path materializing nothing new — see
    /// walk_engine.h for the bit-identical claim this default is load-bearing
    /// for).
    ///
    /// PER-INSTANCE, CONST: fixed for the lifetime of the owning QpEngine and
    /// cannot vary across solve() calls THROUGH THIS FIELD. A caller needing a
    /// different radius per call (a shrink-retry loop) uses
    /// detail::QpSolveOverrides::trust_region_radius instead, which never touches this field — so
    /// one QpEngine serves a whole retry loop keeping its hot-start K0/border
    /// reuse across it. Unlike primal_regularization/dual_regularization, trust_region_radius never
    /// joins the reuse key: bounds never enter K0.
    ///
    /// Validated at solve start on the same domain as the override: >= 0 or
    /// +inf — never negative (it would silently cross lo_eff/up_eff behind an
    /// assert a Release build compiles out), never NaN (read as "disabled", a
    /// meaning only +inf has).
    double trust_region_radius = kInfinity; // not infinity(): see core/types.h

    /// Keep the walk's working set linearly independent. False disables the check.
    ///
    /// Keep the walk's working set linearly independent (detail/qp/walk/ws_independence.h).
    /// false disables the independence check.
    bool independent_working_set = true;

    /// Your assertion that H is positive semidefinite up to the rounding of its entries. Never
    /// verified.
    ///
    /// It is for a Hessian that is convex by construction although its rounded entries can miss
    /// that, as a quasi-Newton approximation can. The SQP solver sets it by itself with
    /// hessian_mode = kLbfgsDamped on its QP engines, the active-set kernel included. With exact
    /// second derivatives you do not need it: a diagonal H with nonnegative entries is seen to be
    /// convex without it, and an end that the SQP solver checks for a way down by negative
    /// curvature is checked all the same. The solver may leave out its search for such a direction
    /// inside a QP. If H has more negative curvature than rounding explains, a QP can therefore end
    /// at a saddle point of its own. The second-order report does not credit the assertion; it
    /// records it as the diagnostic hessian_declared_convex.
    bool hessian_known_convex = false;
};

} // namespace hven
