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
    /// is formally strictly convex. >= 0 and never NaN; 0 is a REAL SETTING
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
    /// kInfeasible on a feasible subproblem.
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
    /// tolerances and not derived from them.
    double feasibility_tol = 1e-9;
    /// The QP's own optimality tolerance. The certificate reads stationarity and multiplier signs
    /// at 10x it; the same note as `qp.feasibility_tol` applies.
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
    std::optional<Index> max_iterations;
    /// Largest Schur-complement border the walk admits before it refactorizes. 0 refactorizes on
    /// every working-set change.
    Index max_schur_border_dimension = 128;
    /// Ceiling on the Schur border's condition estimate; beyond it the walk refactorizes.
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
    double trust_region_radius = std::numeric_limits<double>::infinity();

    /// Keep the walk's working set linearly independent. False disables the check.
    ///
    /// Keep the walk's working set linearly independent (detail/qp/walk/ws_independence.h).
    /// false disables the independence check.
    bool independent_working_set = true;

    /// Caller assertion that H is positive semidefinite, accepted by the walk's convexity
    /// certificate in place of its structural test. Never verified.
    ///
    /// CALLER-ASSERTED CONVEXITY. True says "H is positive semidefinite on all
    /// of R^n", asserted by a caller that built H that way (the quasi-Newton mixed lift, whose
    /// Hessian is PD by construction but not diagonal). The walk's convex certificate
    /// (walk_engine.h section 4c) accepts it in place of its own structural test
    /// (detail::hessian_is_nonneg_diagonal); that is the ONE read of this field, and only with
    /// independent_working_set on. Never verified: a false assertion on an indefinite H lets a
    /// first-order point stand where the saddle exit would have searched. The default keeps the
    /// structural test alone, so default-constructed options behave exactly as before.
    bool hessian_known_convex = false;

    /// Order the start repair's candidate pins by a fixed key: snap a Hessian diagonal that is
    /// rounding noise next to the Hessian's scale to zero, then index. False orders by the raw
    /// diagonal (QPD R1d).
    ///
    /// QPD R1d. The temporary-vertex start repair orders its candidate pins by a FIXED key: the
    /// Hessian diagonal with entries within kBandTauD of the Hessian's largest entry snapped to
    /// zero, then the variable index. False keeps the raw most-negative-diagonal order (stable_sort
    /// on the diagonal).
    bool degeneracy_repair_key = false;

    /// Drop rule: among tied-violation candidates take the first in fixed key order whose angle is
    /// within a small band of the largest angle, instead of the first of the largest angle (QPD
    /// R1b). False keeps the exact largest-angle rule.
    ///
    /// QPD R1b. The drop rule's pick among the in-window candidates (violations within
    /// kEngineDropTieTol of the worst) is the first, in the fixed key order (rows before bounds,
    /// ascending), whose angle is within kBandEtaD of the largest angle, instead of the first of
    /// the largest angle.
    bool degeneracy_drop_band = false;

    /// Ratio test: two-pass largest-pivot choice among near-tied blockers, the step still the
    /// unrelaxed minimum, with an event-cleared closing flag and a lifetime budget (QPD R1a). False
    /// is production's single-pass ratio test.
    ///
    /// QPD R1a. The ratio test is two-pass: the first pass is production's scan (the unrelaxed
    /// minimum alpha_min and its blocker); the second re-decides WHICH near-tied blocker joins (the
    /// minimum fixed key among those within kBandEta of the largest pivot, near-ties judged by a
    /// column-aware bound band of kBandKappaH * feasibility_tol), the step staying alpha_min. A
    /// re-pick that leaves a residual sets an event-cleared closing flag charged against a lifetime
    /// budget of 2(n + mi) units. Mutually exclusive with degeneracy_perturbation (not a supported
    /// combination: QPD-P re-runs the production ratio test on perturbed data).
    bool degeneracy_ratio_band = false;

    /// Exchange: keep the minimum-ratio step but choose the leaving member by the fixed key among
    /// those whose residual multiplier is within a small band, by pivot (QPD R1c). False is
    /// production's rule (most negative multiplier ties).
    ///
    /// QPD R1c. The exchange keeps sigma = sigma_min of the production ratio but changes WHICH
    /// member leaves: among the members whose residual multiplier m - sigma_min v stays within
    /// kBandDeltaM * optimality_tol of zero, the first in the fixed key order whose scaled
    /// coefficient is within kBandEta of the largest. A leaver that is dropped with a larger
    /// residual sets the closing flag, tracking the entering member (budgeted as R1a's).
    bool degeneracy_exchange_band = false;

    /// Experimental: lazily relax near-tied blockers by index-keyed shifts and rerun the production
    /// ratio test; restore the exact data before any terminal verdict (QPD-P). False is the
    /// production walk.
    ///
    /// QPD-P (experimental). Lazy, index-keyed relaxation of the data: when a ratio test has more
    /// than one near-tied blocker, every tied member not yet activated is relaxed outward by a
    /// Weyl-sequence keyed shift (a few thousandths of feasibility_tol times its scale; bounds
    /// capped by their column), and the ratio test is rerun on the perturbed data with the
    /// production rule. A KKT point or an infeasibility certificate reached with a shift active
    /// restores the data, pins exactly and resumes with activation off. The arm is R1d plus this
    /// option; it is not combined with degeneracy_ratio_band (R1a's closing flag reads notes of
    /// the ratio test QPD-P re-runs), and the engine resets R1a's note after that re-run.
    bool degeneracy_perturbation = false;

    /// Experimental: every walk EQP solve converges its dual-regularization-free refinement, so the
    /// step meets its working rows to the refinement floor. False takes one refinement step
    /// (converged only after a release re-admission) and is the production walk.
    ///
    /// EXPERIMENTAL: exact face steps (walk-degen; walk_engine.h, Degeneracy). Default false: the
    /// walk is then exactly the walk before walk-degen. Every EQP solve of the walk
    /// converges its mu-free refinement (eqp_solve.h, THE CONVERGED REFINEMENT: the proximal
    /// target with dual_regularization backed out, primal_regularization kept, no extra
    /// factorization) instead of taking one step, so the step meets its own working rows to the
    /// refinement floor rather than to dual_regularization * |lambda|. That footprint is what made
    /// constraints IMPLIED by the working set (dependent blockers) block with a nonzero rate and
    /// what let the iterate drift off rows it had met. False is the one-step refinement, converged
    /// only from a release re-admission on (the shipped walk before walk-degen). Inert when
    /// dual_regularization is 0. With it on, the walk also arms THE DEAD-END ROW CERTIFICATE,
    /// THE VERIFIED PROBE, THE ASCENT SADDLE RIDE / REFUSAL and THE RATE RULE (walk_engine.h);
    /// all are inert with it off. (The one-step fallback walk it used to arm was removed: every
    /// solve is one walk under one minor cap.) MEASURED (docs/notes/
    /// 2026-12-walk-degenerate-faces.md): together with strict_row_certificate, more correct QP
    /// optima and fewer false ones against independent oracles, but three TRAIN NLP cells the
    /// default solves are lost (outer-iteration defects, under diagnosis) and large QPs cost
    /// ~1.5-2x; hence off.
    bool converged_refinement = false;

    /// Experimental: kOptimal's row contract reads a priced working inequality row on both sides,
    /// and a contract still past 1x after the gray returns is returned kInexact (reason row_gray)
    /// for the caller's acceptance rule instead of certified. False is the one-sided reading and
    /// the gray certificate (the production walk).
    ///
    /// EXPERIMENTAL: the strict row certificate (walk-degen; walk_engine.h, Degeneracy). Default
    /// false (the one-sided reading and the gray certificate, as before walk-degen). kOptimal's row
    /// contract reads a working inequality row on BOTH sides when its multiplier carries
    /// stationarity -- lambda_j * max|a_j| above optimality_tol times the stationarity scale, so
    /// that zeroing it would break the KKT-point test -- because a priced row the point is not on
    /// is a complementarity error the one-sided reading cannot see. And a contract still past 1x
    /// once the gray returns are spent is NOT certified: the terminal certificate is still read
    /// and the answer returns kInexact with reason row_gray, so the caller's acceptance rule
    /// decides; optimal_row_gray_exits counts that exit either way (kInexact under this option,
    /// certified without it). False is the one-sided reading and the gray certificate.
    bool strict_row_certificate = false;

    /// Read the stationarity witness at the walk's kOptimal exit and count the outcome in the
    /// witness counters. Non-enforcing: status, point and every other counter are unchanged. Off
    /// reads nothing.
    ///
    /// M8 QPC-S: read the stationarity witness at the walk's kOptimal exit and COUNT the outcome
    /// in QpCounters::diagnostics.witness (core/solver_counters.h). A non-enforcing reading: with
    /// this on the
    /// walk reads the exported point once more at every kOptimal exit, writes
    /// only `counters.witness`, and returns exactly the status, point, multipliers and every other
    /// counter it returns with this off. The default (false) reads nothing and costs nothing. The
    /// reading is `detail::stationarity_witness_reading` (detail/qp/walk/stationarity_witness.h).
    bool stationarity_witness_reading = false;
};

} // namespace hven
